/*
 * gui service: screen ownership and presents (M2 spec §6.1).
 *
 * Three clients (desktop, app, system) each draw on their own full-screen canvas.
 * Only the owner's updates reach the panel: under the gui lock its canvas is
 * copied into the HAL framebuffer with pos_hal_display_blit() and presented, so
 * the framebuffer has exactly one writer.
 *
 * Fewer flashes (M2.1 spec §1): only the boot's first present clears the panel
 * (clear + present from white). After that the system never picks a Full (GC16)
 * refresh itself: an owner change, the 1 s fallback, the lock page and the wake
 * repaint are all Page (GL16). Full happens only when a client asks for it, the
 * middle-key long press, and the HAL's own every-14th GC16.
 *
 * M4 (PicoLink screen mirror): every blit into the HAL framebuffer is copied into
 * a shadow of the panel (PSRAM, same packed 4-bit layout), and every successful
 * present counts a frame. pos_screen_copy() reads the shadow under its own short
 * lock, so it never waits for a panel refresh (the gui lock is held through one).
 */
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_hal_display.h"
#include "pos_link_sys.h"
#include "pos_mutex.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"
#include "pos_thread.h"
#include "pos_ui_sys.h"

static const char* TAG = POS_SVC_TAG;

#define FALLBACK_MS 1000u
#define WATCH_PERIOD_MS 100u

static PosMutex* s_lock;
static PosCanvas* s_canvas[PosGuiClientCount];
static PosGuiClient s_owner = PosGuiDesktop;
static bool s_first = true;          // the boot's first present: clear + from white
static bool s_need_page = false;     // owner changed: next present is the whole canvas (Page)
static bool s_fallback_armed = false;
static uint32_t s_owner_since_ms;
static PosThread* s_watch;

// M4 screen mirror.
#define SHADOW_STRIDE (POS_SVC_SCREEN_W / 2)
#define SHADOW_BYTES ((size_t)SHADOW_STRIDE * POS_SVC_SCREEN_H)
#define FRAME_WAIT_POLL_MS 20u
_Static_assert(SHADOW_BYTES == POS_LINK_SCREEN_BYTES, "shadow layout = pos_link_sys.h");
static uint8_t* s_shadow;            // what the HAL framebuffer holds, NULL without PSRAM
static PosMutex* s_shadow_lock;
static volatile uint32_t s_frame = 1;

static void shadow_clear(void) {
    if (s_shadow == NULL) return;
    (void)pos_mutex_acquire(s_shadow_lock, POS_FOREVER);
    memset(s_shadow, 0xFF, SHADOW_BYTES);  // the HAL's clear leaves a white framebuffer
    (void)pos_mutex_release(s_shadow_lock);
}

// Same rectangle as the blit (x even, inside the screen). An odd width ends in
// half a byte: only its low nibble (pixel x + w - 1) is taken.
static void shadow_rect(const uint8_t* src, int stride, int x, int y, int w, int h) {
    if (s_shadow == NULL || w <= 0 || h <= 0) return;
    const size_t full = (size_t)w / 2u;
    const bool odd = (w & 1) != 0;
    (void)pos_mutex_acquire(s_shadow_lock, POS_FOREVER);
    for (int row = 0; row < h; row++) {
        const uint8_t* s = src + (size_t)row * (size_t)stride;
        uint8_t* d = s_shadow + (size_t)(y + row) * SHADOW_STRIDE + (size_t)(x / 2);
        memcpy(d, s, full);
        if (odd) d[full] = (uint8_t)((d[full] & 0xF0u) | (s[full] & 0x0Fu));
    }
    (void)pos_mutex_release(s_shadow_lock);
}

static void frame_done(esp_err_t err) {
    if (err != ESP_OK) return;
    uint32_t next = s_frame + 1u;
    if (next == 0) next = 1;  // never 0
    s_frame = next;
}

static void lock(void) { (void)pos_mutex_acquire(s_lock, POS_FOREVER); }
static void unlock(void) { (void)pos_mutex_release(s_lock); }

static void blit_rect(const PosCanvas* c, int x, int y, int w, int h) {
    const uint8_t* data = pos_canvas_data(c);
    const int stride = pos_canvas_stride(c);
    if (data == NULL) return;
    const PosHalRect r = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h };
    const uint8_t* src = data + (size_t)y * (size_t)stride + (size_t)(x / 2);
    pos_hal_display_blit(r, src, stride);
    shadow_rect(src, stride, x, y, w, h);
}

static void blit_all(const PosCanvas* c) { blit_rect(c, 0, 0, pos_canvas_width(c), pos_canvas_height(c)); }

// Clip `area` to the canvas and widen it to an even x, so the source pointer
// starts on a byte. False when nothing is left.
static bool fast_area(const PosCanvas* c, const PosRect* area, PosHalRect* out) {
    int x = area->x, y = area->y, w = area->w, h = area->h;
    const int cw = pos_canvas_width(c), ch = pos_canvas_height(c);
    if (w <= 0 || h <= 0) return false;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > cw) w = cw - x;
    if (y + h > ch) h = ch - y;
    if (w <= 0 || h <= 0) return false;
    if (x & 1) { x--; w++; }
    *out = (PosHalRect){ (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h };
    return true;
}

// Caller holds the lock and `client` owns the screen.
static esp_err_t push(PosGuiClient client, PosRefresh mode, const PosRect* area) {
    const PosCanvas* c = s_canvas[client];
    if (c == NULL) return ESP_ERR_INVALID_STATE;
    esp_err_t err;
    if (s_first) {
        err = pos_hal_display_clear();  // also resets the framebuffer to white
        shadow_clear();
        blit_all(c);
        if (err == ESP_OK) err = pos_hal_display_present_from_white();
        if (err == ESP_OK) s_first = false;
    } else if (mode == PosRefreshFull) {
        blit_all(c);
        err = pos_hal_display_present(NULL, PosHalRefreshFull);
    } else if (mode == PosRefreshFast && !s_need_page) {
        if (area != NULL) {
            PosHalRect r;
            if (!fast_area(c, area, &r)) return ESP_ERR_INVALID_ARG;
            blit_rect(c, r.x, r.y, r.w, r.h);
            err = pos_hal_display_present(&r, PosHalRefreshFast);
        } else {
            blit_all(c);
            err = pos_hal_display_present(NULL, PosHalRefreshFast);
        }
    } else if (mode == PosRefreshPage && area != NULL && client != PosGuiApp && !s_need_page) {
        // Desktop / system: Page on one area only (e.g. the Wi-Fi tile after a
        // connect), the rest of the panel is not touched. Apps keep the API 0.x
        // rule "area is used by Fast only".
        PosHalRect r;
        if (!fast_area(c, area, &r)) return ESP_ERR_INVALID_ARG;
        blit_rect(c, r.x, r.y, r.w, r.h);
        err = pos_hal_display_present(&r, PosHalRefreshPage);
    } else {
        // Auto and Page; and any first update after an owner change, so the
        // previous owner's picture is replaced everywhere, not just in a Fast area.
        blit_all(c);
        err = pos_hal_display_present(NULL, PosHalRefreshPage);
    }
    if (err == ESP_OK) {
        s_need_page = false;
        s_fallback_armed = false;
    }
    frame_done(err);
    return err;
}

esp_err_t pos_gui_update(PosGuiClient client, PosRefresh mode, const PosRect* area) {
    if (client >= PosGuiClientCount || s_lock == NULL) return ESP_ERR_INVALID_ARG;
    if (mode > PosRefreshFull) return ESP_ERR_INVALID_ARG;
    lock();
    esp_err_t err = ESP_OK;
    if (client == s_owner) err = push(client, mode, area);
    unlock();
    if (err != ESP_OK) ESP_LOGW(TAG, "M2: gui update client=%d mode=%d: %s", (int)client, (int)mode, esp_err_to_name(err));
    return err;
}

void pos_gui_set_owner(PosGuiClient client) {
    if (client >= PosGuiClientCount || s_lock == NULL) return;
    lock();
    if (client != s_owner) {
        s_owner = client;
        s_need_page = true;
        s_fallback_armed = true;
        s_owner_since_ms = pos_svc_millis();
    }
    unlock();
}

void pos_gui_release_app(void) {
    if (s_lock == NULL) return;
    lock();
    const bool owned = s_owner == PosGuiApp;
    unlock();
    if (owned) pos_gui_set_owner(PosGuiDesktop);
}

PosGuiClient pos_gui_owner(void) {
    if (s_lock == NULL) return PosGuiDesktop;
    lock();
    const PosGuiClient o = s_owner;
    unlock();
    return o;
}

esp_err_t pos_gui_show_page(PosGuiClient client) {
    if (client >= PosGuiClientCount || s_lock == NULL) return ESP_ERR_INVALID_ARG;
    lock();
    if (client != s_owner) {
        s_owner = client;
        s_owner_since_ms = pos_svc_millis();
    }
    // push() keeps the boot's clear + from-white if nothing was shown yet.
    const esp_err_t err = push(client, PosRefreshPage, NULL);
    if (err != ESP_OK) {
        // Not shown: let the fallback try again.
        s_need_page = true;
        s_fallback_armed = true;
    }
    unlock();
    if (err != ESP_OK) ESP_LOGW(TAG, "M2: gui show_page client=%d: %s", (int)client, esp_err_to_name(err));
    return err;
}

esp_err_t pos_gui_show_clear_full(PosGuiClient client) {
    if (client >= PosGuiClientCount || s_lock == NULL) return ESP_ERR_INVALID_ARG;
    lock();
    if (client != s_owner) {
        s_owner = client;
        s_owner_since_ms = pos_svc_millis();
    }
    const PosCanvas* c = s_canvas[client];
    if (c == NULL) {
        unlock();
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = pos_hal_display_clear();
    shadow_clear();
    blit_all(c);
    if (err == ESP_OK) err = pos_hal_display_present_from_white();
    frame_done(err);
    if (err == ESP_OK) {
        s_first = false;
        s_need_page = false;
        s_fallback_armed = false;
    }
    unlock();
    if (err != ESP_OK) ESP_LOGW(TAG, "M2: gui show_clear_full client=%d: %s", (int)client, esp_err_to_name(err));
    return err;
}

esp_err_t pos_gui_refresh_full(void) {
    if (s_lock == NULL) return ESP_ERR_INVALID_STATE;
    lock();
    const esp_err_t err = push(s_owner, PosRefreshFull, NULL);
    unlock();
    return err;
}

PosCanvas* pos_gui_canvas(PosGuiClient client) {
    if (client >= PosGuiClientCount) return NULL;
    return s_canvas[client];
}

void pos_gui_set_app_canvas(PosCanvas* canvas) {
    if (s_lock == NULL) return;
    lock();
    s_canvas[PosGuiApp] = canvas;
    unlock();
}

// A new owner that stays silent for a second gets its canvas shown anyway.
static int32_t watch_thread(void* ctx) {
    (void)ctx;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(WATCH_PERIOD_MS));
        lock();
        if (s_fallback_armed && pos_ms_elapsed(pos_svc_millis(), s_owner_since_ms, FALLBACK_MS)) {
            s_fallback_armed = false;
            const esp_err_t err = push(s_owner, PosRefreshPage, NULL);
            ESP_LOGI(TAG, "M2: gui fallback page refresh client=%d: %s", (int)s_owner, esp_err_to_name(err));
        }
        unlock();
    }
    return 0;
}

esp_err_t pos_gui_init(void) {
    if (s_lock != NULL) return ESP_OK;
    s_lock = pos_mutex_alloc();
    if (s_lock == NULL) return ESP_ERR_NO_MEM;
    s_canvas[PosGuiDesktop] = pos_canvas_alloc(POS_SVC_SCREEN_W, POS_SVC_SCREEN_H);
    s_canvas[PosGuiSystem] = pos_canvas_alloc(POS_SVC_SCREEN_W, POS_SVC_SCREEN_H);
    if (s_canvas[PosGuiDesktop] == NULL || s_canvas[PosGuiSystem] == NULL) return ESP_ERR_NO_MEM;
    // M4: the mirror is optional; without it pos_screen_copy() says ESP_ERR_NO_MEM.
    s_shadow_lock = pos_mutex_alloc();
    s_shadow = s_shadow_lock != NULL ? heap_caps_malloc(SHADOW_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
    if (s_shadow != NULL) {
        memset(s_shadow, 0xFF, SHADOW_BYTES);
    } else {
        ESP_LOGW(TAG, "M4: screen mirror buffer missing (%u bytes PSRAM)", (unsigned)SHADOW_BYTES);
    }
    const PosThreadConfig cfg = {
        .name = "gui_watch",
        .stack_size = 4096,
        .priority = PosPriorityNormal,
        .core = POS_CORE_ANY,
        .app_id = POS_APP_NONE,
    };
    s_watch = pos_thread_start(&cfg, watch_thread, NULL);
    return s_watch != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

/* ---- M4: screen mirror (pos_link_sys.h) ---- */

uint32_t pos_screen_frame_id(void) { return s_frame; }

uint32_t pos_screen_wait(uint32_t after, uint32_t timeout_ms) {
    const uint32_t start = pos_svc_millis();
    for (;;) {
        const uint32_t f = s_frame;
        if (f != after || pos_ms_elapsed(pos_svc_millis(), start, timeout_ms)) return f;
        vTaskDelay(pdMS_TO_TICKS(FRAME_WAIT_POLL_MS));
    }
}

esp_err_t pos_screen_copy(uint8_t* out, size_t out_size, uint32_t* frame_id, bool* locked, char* app_dir,
                          size_t app_dir_size) {
    if (out == NULL || out_size < POS_LINK_SCREEN_BYTES) return ESP_ERR_INVALID_ARG;
    if (s_shadow == NULL) return ESP_ERR_NO_MEM;
    (void)pos_mutex_acquire(s_shadow_lock, POS_FOREVER);
    memcpy(out, s_shadow, SHADOW_BYTES);
    const uint32_t f = s_frame;
    (void)pos_mutex_release(s_shadow_lock);
    if (frame_id != NULL) *frame_id = f;
    if (locked != NULL) *locked = pos_power_is_locked();
    if (app_dir != NULL && app_dir_size > 0 && !pos_loader_running_dir(app_dir, app_dir_size)) app_dir[0] = '\0';
    return ESP_OK;
}
