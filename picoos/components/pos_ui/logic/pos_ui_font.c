/*
 * pos_ui fonts: stb_truetype rasterising and the glyph cache (M2 spec §5.2).
 *
 * - Glyph coverage (0..255) goes through a gamma 0.6 curve (TTF_COVER_GAMMA of the
 *   vendor firmware's ttf_font.h) and is stored as 4-bit gray (0 = no ink, 15 = full).
 * - Cache key (code point, size, style); entries live in a hash table and an LRU
 *   list; the total of all entries stays within cache_bytes (the bucket table is
 *   carved out of the same budget). A glyph larger than the whole budget is drawn
 *   from a temporary entry and not kept.
 * - Bold: glyphs the bold font has come from it; everything else is the regular
 *   glyph widened horizontally by max(1, size / 24) px (synthetic emboldening).
 * - The cache, the statistics and rasterising are guarded by one pos_mutex, so any
 *   thread may draw text. Advances (pos_text_width) only read the immutable font
 *   tables and take no lock.
 * - Fonts are trusted data (built into the firmware); the table directory is
 *   bounds-checked before stb_truetype sees it, the glyph data is not.
 */
#include <math.h>
#include <string.h>

#include "pos_mutex.h"
#include "pos_ui_internal.h"
#include "pos_ui_sys.h"

/* ---- stb_truetype, compiled here with our allocator ---- */
#define STBTT_malloc(x, u) ((void)(u), pos_ui_alloc(x))
#define STBTT_free(x, u) ((void)(u), pos_ui_free(x))
#define STBTT_assert(x) ((void)0)
#define STBTT_STATIC  // keep stbtt_* out of the global symbol table
#define STB_TRUETYPE_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define COVER_GAMMA 0.6f
#define PX_MIN 8
#define PX_MAX 256
#define LOCK_TIMEOUT_MS 0xFFFFFFFFu

typedef struct Glyph {
    struct Glyph* hnext;  ///< hash chain
    struct Glyph* prev;   ///< LRU list, head = most recently used
    struct Glyph* next;
    uint32_t cp;
    uint16_t size;
    uint8_t style;
    uint8_t missing;      ///< drawn as the hollow box
    int16_t advance;
    int16_t left;         ///< bitmap x relative to the pen
    int16_t top;          ///< bitmap y relative to the baseline
    int16_t w;
    int16_t h;
    uint32_t bytes;       ///< size of this allocation
    uint8_t data[];       ///< packed 4-bit coverage, stride (w + 1) / 2
} Glyph;

static PosMutex* s_lock;
static bool s_ready;
static stbtt_fontinfo s_regular;
static stbtt_fontinfo s_bold;
static bool s_has_bold;
static uint8_t s_cover[256];

static Glyph** s_buckets;
static uint32_t s_bucket_count;  ///< power of two
static size_t s_budget;          ///< bytes available to glyph entries
static Glyph* s_lru_head;
static Glyph* s_lru_tail;
static PosUiFontStats s_stats;

/* ---- Small helpers ---- */

int pos_ui_clamp_size(int size_px) {
    return size_px < PX_MIN ? PX_MIN : (size_px > PX_MAX ? PX_MAX : size_px);
}

static int iround(float v) {
    return (int)floorf(v + 0.5f);
}

static int embolden_px(int size_px) {
    const int e = size_px / 24;
    return e < 1 ? 1 : e;
}

static void lock(void) {
    (void)pos_mutex_acquire(s_lock, LOCK_TIMEOUT_MS);
}

static void unlock(void) {
    (void)pos_mutex_release(s_lock);
}

/* ---- Font validation ---- */

static uint32_t be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/// The sfnt table directory and every table record lie inside the buffer.
static bool sfnt_bounds_ok(const uint8_t* data, size_t size) {
    if (data == NULL || size < 12) return false;
    const uint32_t tag = be32(data);
    if (tag != 0x00010000u && tag != 0x74727565u /* 'true' */ && tag != 0x4F54544Fu /* 'OTTO' */) {
        return false;
    }
    const uint32_t tables = ((uint32_t)data[4] << 8) | data[5];
    if (tables == 0 || 12u + 16u * (size_t)tables > size) return false;
    for (uint32_t i = 0; i < tables; i++) {
        const uint8_t* rec = data + 12 + 16 * (size_t)i;
        const uint64_t off = be32(rec + 8);
        const uint64_t len = be32(rec + 12);
        if (off + len > size) return false;
    }
    return true;
}

static bool load_font(stbtt_fontinfo* info, const uint8_t* data, size_t size) {
    if (!sfnt_bounds_ok(data, size)) return false;
    memset(info, 0, sizeof(*info));
    return stbtt_InitFont(info, data, 0) != 0;
}

/* ---- Glyph source and metrics (lock-free: fonts are read-only once ready) ---- */

typedef struct {
    const stbtt_fontinfo* font;
    int glyph;
    float scale;
    int embolden;
} GlyphSrc;

/// false: no glyph, draw the box.
static bool resolve(uint32_t cp, int size_px, PosFontStyle style, GlyphSrc* out) {
    if (!s_ready || cp == 0) return false;
    if (style == PosFontBold && s_has_bold) {
        const int g = stbtt_FindGlyphIndex(&s_bold, (int)cp);
        if (g != 0) {
            out->font = &s_bold;
            out->glyph = g;
            out->scale = stbtt_ScaleForPixelHeight(&s_bold, (float)size_px);
            out->embolden = 0;
            return true;
        }
    }
    const int g = stbtt_FindGlyphIndex(&s_regular, (int)cp);
    if (g == 0) return false;
    out->font = &s_regular;
    out->glyph = g;
    out->scale = stbtt_ScaleForPixelHeight(&s_regular, (float)size_px);
    out->embolden = style == PosFontBold ? embolden_px(size_px) : 0;
    return true;
}

static int box_advance(int size_px) {
    return (size_px + 1) / 2;
}

static int src_advance(const GlyphSrc* src) {
    int adv = 0;
    int lsb = 0;
    stbtt_GetGlyphHMetrics(src->font, src->glyph, &adv, &lsb);
    return iround((float)adv * src->scale) + src->embolden;
}

int pos_ui_glyph_advance(uint32_t cp, int size_px, PosFontStyle style) {
    size_px = pos_ui_clamp_size(size_px);
    GlyphSrc src;
    if (!resolve(cp, size_px, style, &src)) return box_advance(size_px);
    return src_advance(&src);
}

int pos_ui_font_ascent(int size_px) {
    size_px = pos_ui_clamp_size(size_px);
    if (!s_ready) return (size_px * 4 + 2) / 5;
    int ascent = 0;
    int descent = 0;
    int gap = 0;
    stbtt_GetFontVMetrics(&s_regular, &ascent, &descent, &gap);
    return iround((float)ascent * stbtt_ScaleForPixelHeight(&s_regular, (float)size_px));
}

bool pos_ui_font_has(uint32_t cp) {
    return s_ready && cp != 0 && stbtt_FindGlyphIndex(&s_regular, (int)cp) != 0;
}

/* ---- Cache (caller holds s_lock) ---- */

static uint32_t key_hash(uint32_t cp, int size_px, PosFontStyle style) {
    uint32_t h = cp * 2654435761u;
    h ^= (uint32_t)size_px * 40503u + (uint32_t)style * 97u;
    h ^= h >> 15;
    return h;
}

static void lru_unlink(Glyph* g) {
    if (g->prev != NULL) g->prev->next = g->next; else s_lru_head = g->next;
    if (g->next != NULL) g->next->prev = g->prev; else s_lru_tail = g->prev;
    g->prev = g->next = NULL;
}

static void lru_push_front(Glyph* g) {
    g->prev = NULL;
    g->next = s_lru_head;
    if (s_lru_head != NULL) s_lru_head->prev = g;
    s_lru_head = g;
    if (s_lru_tail == NULL) s_lru_tail = g;
}

static void cache_remove(Glyph* g) {
    Glyph** pp = &s_buckets[key_hash(g->cp, g->size, (PosFontStyle)g->style) & (s_bucket_count - 1)];
    while (*pp != NULL && *pp != g) pp = &(*pp)->hnext;
    if (*pp == g) *pp = g->hnext;
    lru_unlink(g);
    s_stats.glyphs--;
    s_stats.bytes -= g->bytes;
    pos_ui_free(g);
}

static void cache_drop_all(void) {
    while (s_lru_head != NULL) cache_remove(s_lru_head);
    pos_ui_free(s_buckets);
    s_buckets = NULL;
    s_bucket_count = 0;
    s_budget = 0;
}

static Glyph* cache_find(uint32_t cp, int size_px, PosFontStyle style) {
    if (s_buckets == NULL) return NULL;
    for (Glyph* g = s_buckets[key_hash(cp, size_px, style) & (s_bucket_count - 1)]; g != NULL; g = g->hnext) {
        if (g->cp == cp && g->size == size_px && g->style == (uint8_t)style) return g;
    }
    return NULL;
}

/// Insert g, evicting least recently used entries. false: g does not fit at all.
static bool cache_insert(Glyph* g) {
    if (s_buckets == NULL || g->bytes > s_budget) return false;
    while (s_lru_tail != NULL && (size_t)s_stats.bytes + g->bytes > s_budget) {
        cache_remove(s_lru_tail);
        s_stats.evictions++;
    }
    Glyph** head = &s_buckets[key_hash(g->cp, g->size, (PosFontStyle)g->style) & (s_bucket_count - 1)];
    g->hnext = *head;
    *head = g;
    lru_push_front(g);
    s_stats.glyphs++;
    s_stats.bytes += g->bytes;
    return true;
}

/// Rasterise one glyph into a new entry (not yet in the cache). NULL: no memory.
static Glyph* glyph_build(uint32_t cp, int size_px, PosFontStyle style) {
    GlyphSrc src;
    const bool found = resolve(cp, size_px, style, &src);
    int x0 = 0;
    int y0 = 0;
    int gw = 0;
    int gh = 0;
    uint8_t* cover = NULL;
    if (found) {
        int x1 = 0;
        int y1 = 0;
        stbtt_GetGlyphBitmapBox(src.font, src.glyph, src.scale, src.scale, &x0, &y0, &x1, &y1);
        gw = x1 - x0;
        gh = y1 - y0;
        if (gw > 0 && gh > 0) {
            cover = (uint8_t*)pos_ui_alloc((size_t)gw * (size_t)gh);
            if (cover == NULL) return NULL;
            stbtt_MakeGlyphBitmap(src.font, cover, gw, gh, gw, src.scale, src.scale, src.glyph);
        } else {
            gw = gh = 0;
        }
    }
    const int ow = gw > 0 ? gw + (found ? src.embolden : 0) : 0;
    const size_t stride = ((size_t)ow + 1) / 2;
    const size_t bytes = sizeof(Glyph) + stride * (size_t)gh;
    Glyph* g = (Glyph*)pos_ui_alloc(bytes);
    if (g == NULL) {
        pos_ui_free(cover);
        return NULL;
    }
    memset(g, 0, bytes);
    g->cp = cp;
    g->size = (uint16_t)size_px;
    g->style = (uint8_t)style;
    g->missing = found ? 0 : 1;
    g->advance = (int16_t)(found ? src_advance(&src) : box_advance(size_px));
    g->left = (int16_t)x0;
    g->top = (int16_t)y0;
    g->w = (int16_t)ow;
    g->h = (int16_t)gh;
    g->bytes = (uint32_t)bytes;
    if (cover != NULL) {
        const int emb = src.embolden;
        for (int y = 0; y < gh; y++) {
            const uint8_t* row = cover + (size_t)y * (size_t)gw;
            uint8_t* dst = g->data + (size_t)y * stride;
            for (int x = 0; x < ow; x++) {
                // Synthetic bold: each pixel takes the strongest coverage of the emb
                // pixels to its left (horizontal dilation).
                uint8_t c = 0;
                for (int k = 0; k <= emb; k++) {
                    const int sx = x - k;
                    if (sx >= 0 && sx < gw && row[sx] > c) c = row[sx];
                }
                const uint8_t v = s_cover[c];
                dst[x >> 1] |= (x & 1) ? (uint8_t)(v << 4) : v;
            }
        }
        pos_ui_free(cover);
    }
    return g;
}

/* ---- Drawing ---- */

static void fill_clipped(PosCanvas* c, const PosUiClip* clip, int x, int y, int w, int h, uint8_t gray) {
    const int x0 = x > clip->x0 ? x : clip->x0;
    const int y0 = y > clip->y0 ? y : clip->y0;
    const int x1 = x + w < clip->x1 ? x + w : clip->x1;
    const int y1 = y + h < clip->y1 ? y + h : clip->y1;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) pos_ui_px_set(c, px, py, gray);
    }
}

/// Hollow box for a missing glyph: inside the advance, from about cap height down
/// to the baseline.
static void draw_missing(PosCanvas* c, const PosUiClip* clip, int pen_x, int baseline, int size_px,
                         PosFontStyle style, uint8_t gray) {
    const int adv = box_advance(size_px);
    const int margin = adv / 8;
    const int bw = adv - 2 * margin;
    const int bh = (size_px * 9 + 10) / 20;
    int t = size_px / 20;
    if (t < 1) t = 1;
    if (style == PosFontBold) t += embolden_px(size_px);
    if (2 * t >= bw) t = bw / 2 > 0 ? bw / 2 : 1;
    const int bx = pen_x + margin;
    const int by = baseline - bh;
    fill_clipped(c, clip, bx, by, bw, t, gray);
    fill_clipped(c, clip, bx, by + bh - t, bw, t, gray);
    fill_clipped(c, clip, bx, by + t, t, bh - 2 * t, gray);
    fill_clipped(c, clip, bx + bw - t, by + t, t, bh - 2 * t, gray);
}

static void draw_entry(PosCanvas* c, const PosUiClip* clip, int pen_x, int baseline, const Glyph* g,
                       uint8_t gray) {
    const int gx = pen_x + g->left;
    const int gy = baseline + g->top;
    const int x0 = gx > clip->x0 ? gx : clip->x0;
    const int y0 = gy > clip->y0 ? gy : clip->y0;
    const int x1 = gx + g->w < clip->x1 ? gx + g->w : clip->x1;
    const int y1 = gy + g->h < clip->y1 ? gy + g->h : clip->y1;
    const size_t stride = ((size_t)g->w + 1) / 2;
    for (int py = y0; py < y1; py++) {
        const uint8_t* row = g->data + (size_t)(py - gy) * stride;
        for (int px = x0; px < x1; px++) {
            const int sx = px - gx;
            const uint8_t a = (sx & 1) ? (uint8_t)(row[sx >> 1] >> 4) : (uint8_t)(row[sx >> 1] & 0x0F);
            if (a == 0) continue;
            if (a == 15) {
                pos_ui_px_set(c, px, py, gray);
            } else {
                const int old = pos_ui_px_get(c, px, py);
                const int v = (old * 15 + (gray - old) * a + 7) / 15;
                pos_ui_px_set(c, px, py, (uint8_t)v);
            }
        }
    }
}

void pos_ui_glyph_draw(PosCanvas* canvas, const PosUiClip* clip, int pen_x, int baseline, uint32_t cp,
                       int size_px, PosFontStyle style, uint8_t gray) {
    size_px = pos_ui_clamp_size(size_px);
    gray = pos_ui_clamp_gray(gray);
    if (!s_ready) {
        draw_missing(canvas, clip, pen_x, baseline, size_px, style, gray);
        return;
    }
    lock();
    Glyph* g = cache_find(cp, size_px, style);
    bool temporary = false;
    if (g != NULL) {
        s_stats.hits++;
        lru_unlink(g);
        lru_push_front(g);
    } else {
        s_stats.misses++;
        g = glyph_build(cp, size_px, style);
        if (g != NULL && !cache_insert(g)) temporary = true;
    }
    if (g == NULL || g->missing) {
        draw_missing(canvas, clip, pen_x, baseline, size_px, style, gray);
    } else {
        draw_entry(canvas, clip, pen_x, baseline, g, gray);
    }
    if (temporary) pos_ui_free(g);
    unlock();
}

/* ---- System API ---- */

bool pos_ui_font_init(const uint8_t* regular, size_t regular_size, const uint8_t* bold, size_t bold_size,
                      size_t cache_bytes) {
    if (s_lock == NULL) {
        s_lock = pos_mutex_alloc();
        if (s_lock == NULL) return false;
    }
    lock();
    // Re-initialising (tests do) drops the cache; callers must not draw meanwhile.
    s_ready = false;
    cache_drop_all();
    memset(&s_stats, 0, sizeof(s_stats));
    s_has_bold = false;

    bool ok = load_font(&s_regular, regular, regular_size);
    if (ok && bold != NULL) {
        ok = load_font(&s_bold, bold, bold_size);
        s_has_bold = ok;
    }
    if (ok) {
        for (int i = 0; i < 256; i++) {
            const int v = iround(15.f * powf((float)i / 255.f, COVER_GAMMA));
            s_cover[i] = (uint8_t)(v < 0 ? 0 : (v > 15 ? 15 : v));
        }
        uint32_t count = 16;
        while (count < 1024 && (size_t)count * sizeof(Glyph*) * 32 <= cache_bytes) count *= 2;
        const size_t table = (size_t)count * sizeof(Glyph*);
        s_buckets = (Glyph**)pos_ui_alloc(table);
        if (s_buckets == NULL) {
            ok = false;
        } else {
            memset(s_buckets, 0, table);
            s_bucket_count = count;
            s_budget = cache_bytes > table ? cache_bytes - table : 0;
        }
    }
    if (!ok) s_has_bold = false;
    s_ready = ok;
    unlock();
    return ok;
}

void pos_ui_font_stats(PosUiFontStats* out) {
    if (out == NULL) return;
    if (s_lock == NULL) {
        memset(out, 0, sizeof(*out));
        return;
    }
    lock();
    *out = s_stats;
    unlock();
}
