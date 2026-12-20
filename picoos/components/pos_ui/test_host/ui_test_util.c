/*
 * Helpers shared by the pos_ui host tests.
 */
#include "ui_test_util.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

InkBox ui_ink(const PosCanvas* c, uint8_t bg) {
    InkBox b = {0, 0, 0, 0, 0};
    const int w = pos_canvas_width(c);
    const int h = pos_canvas_height(c);
    b.x0 = w;
    b.y0 = h;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (pos_canvas_get_pixel(c, x, y) == bg) continue;
            b.count++;
            if (x < b.x0) b.x0 = x;
            if (y < b.y0) b.y0 = y;
            if (x + 1 > b.x1) b.x1 = x + 1;
            if (y + 1 > b.y1) b.y1 = y + 1;
        }
    }
    if (b.count == 0) b.x0 = b.y0 = 0;
    return b;
}

bool ui_canvas_equal(const PosCanvas* a, const PosCanvas* b) {
    if (pos_canvas_width(a) != pos_canvas_width(b) || pos_canvas_height(a) != pos_canvas_height(b)) return false;
    for (int y = 0; y < pos_canvas_height(a); y++) {
        for (int x = 0; x < pos_canvas_width(a); x++) {
            if (pos_canvas_get_pixel(a, x, y) != pos_canvas_get_pixel(b, x, y)) return false;
        }
    }
    return true;
}

bool ui_bytes_equal(const PosCanvas* a, const PosCanvas* b) {
    if (pos_canvas_stride(a) != pos_canvas_stride(b) || pos_canvas_height(a) != pos_canvas_height(b)) return false;
    return memcmp(pos_canvas_data(a), pos_canvas_data(b),
                  (size_t)pos_canvas_stride(a) * (size_t)pos_canvas_height(a)) == 0;
}

/* ---- Guarded allocator ---- */

#define GUARD_BYTES 64
#define GUARD_FILL 0xA5
#define MAX_BLOCKS 65536

typedef struct {
    unsigned char* base;
    size_t size;
} Block;

static Block s_blocks[MAX_BLOCKS];
static long s_live;
static long s_total;
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;

static void* guard_alloc(size_t size) {
    unsigned char* p = (unsigned char*)malloc(size + GUARD_BYTES);
    if (p == NULL) return NULL;
    memset(p + size, GUARD_FILL, GUARD_BYTES);
    pthread_mutex_lock(&s_mx);
    for (int i = 0; i < MAX_BLOCKS; i++) {
        if (s_blocks[i].base == NULL) {
            s_blocks[i].base = p;
            s_blocks[i].size = size;
            break;
        }
    }
    s_live++;
    s_total++;
    pthread_mutex_unlock(&s_mx);
    return p;
}

static void guard_free(void* ptr) {
    // Blocks from before ui_guard_alloc_install() (plain malloc) are just freed.
    pthread_mutex_lock(&s_mx);
    for (int i = 0; i < MAX_BLOCKS; i++) {
        if (s_blocks[i].base == ptr) {
            s_blocks[i].base = NULL;
            s_live--;
            break;
        }
    }
    pthread_mutex_unlock(&s_mx);
    free(ptr);
}

void ui_guard_alloc_install(void) {
    pthread_mutex_lock(&s_mx);
    s_live = 0;
    s_total = 0;
    pthread_mutex_unlock(&s_mx);
    pos_ui_set_allocator(guard_alloc, guard_free);
}

void ui_guard_alloc_remove(void) {
    pos_ui_set_allocator(NULL, NULL);
}

long ui_guard_live(void) {
    return s_live;
}

long ui_guard_total(void) {
    return s_total;
}

bool ui_guard_intact(void) {
    bool ok = true;
    pthread_mutex_lock(&s_mx);
    for (int i = 0; i < MAX_BLOCKS && ok; i++) {
        if (s_blocks[i].base == NULL) continue;
        const unsigned char* g = s_blocks[i].base + s_blocks[i].size;
        for (int k = 0; k < GUARD_BYTES; k++) {
            if (g[k] != GUARD_FILL) {
                ok = false;
                break;
            }
        }
    }
    pthread_mutex_unlock(&s_mx);
    return ok;
}

/* ---- Fonts ---- */

static uint8_t* load_file(const char* name, size_t* size) {
    // __FILE__ is .../components/pos_ui/test_host/ui_test_util.c (absolute: the
    // runner passes resolved paths).
    char path[1024];
    snprintf(path, sizeof(path), "%s", __FILE__);
    char* cut = strstr(path, "components");
    if (cut == NULL) return NULL;
    snprintf(cut, sizeof(path) - (size_t)(cut - path), "assets/fonts/%s", name);
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* data = (uint8_t*)malloc((size_t)n);
    if (data != NULL && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return data;
}

const uint8_t* ui_font_regular(size_t* size) {
    static uint8_t* data;
    static size_t n;
    if (data == NULL) data = load_file("picoos_ui_regular.ttf", &n);
    *size = n;
    return data;
}

const uint8_t* ui_font_bold(size_t* size) {
    static uint8_t* data;
    static size_t n;
    if (data == NULL) data = load_file("picoos_ui_bold.ttf", &n);
    *size = n;
    return data;
}

bool ui_font_init(size_t cache_bytes) {
    size_t rn = 0;
    size_t bn = 0;
    const uint8_t* r = ui_font_regular(&rn);
    const uint8_t* b = ui_font_bold(&bn);
    if (r == NULL || b == NULL) return false;
    return pos_ui_font_init(r, rn, b, bn, cache_bytes);
}
