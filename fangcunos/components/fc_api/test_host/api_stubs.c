/*
 * Link stand-ins for the host test of fc_api_symbols.c: every whitelisted
 * FangCunOS function and compiler run-time helper gets a body, so the table links.
 * Only addresses matter; nothing here is called. Generated once by hand from the csv.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>

#include "fc_api.h"
#include "fc_api_sys.h"
#include "fc_ui.h"

bool fc_app_next_event(FcEvent* e, uint32_t t) { (void)e; (void)t; return false; }
bool fc_app_exit_requested(void) { return false; }
FcCanvas* fc_app_canvas(void) { return NULL; }
int fc_app_update(FcRefresh m, const FcRect* a) { (void)m; (void)a; return 0; }
uint32_t fc_app_millis(void) { return 0; }
void fc_app_sleep_ms(uint32_t ms) { (void)ms; }
bool fc_app_time(uint32_t* t) { (void)t; return false; }
uint32_t fc_app_random(void) { return 4; }
void fc_app_log(const char* f, ...) { (void)f; }
const char* fc_app_id(void) { return ""; }
int fc_app_dialog(const char* t, const char* b, const char* o, const char* c) { (void)t; (void)b; (void)o; (void)c; return 0; }
int fc_app_beep(uint32_t f, uint32_t ms) { (void)f; (void)ms; return 0; }
int fc_app_play(const FcNote* n, int c) { (void)n; (void)c; return 0; }
void fc_app_sound_stop(void) {}
int fc_file_open(const char* p, uint32_t f) { (void)p; (void)f; return -1; }
int fc_file_close(int h) { (void)h; return -1; }
int fc_file_read(int h, void* b, uint32_t n) { (void)h; (void)b; (void)n; return -1; }
int fc_file_write(int h, const void* b, uint32_t n) { (void)h; (void)b; (void)n; return -1; }
int fc_file_seek(int h, int32_t o, int w) { (void)h; (void)o; (void)w; return -1; }
int fc_file_sync(int h) { (void)h; return -1; }
int fc_file_stat(const char* p, FcFileStat* o) { (void)p; (void)o; return -1; }
int fc_file_remove(const char* p) { (void)p; return -1; }
int fc_file_rename(const char* a, const char* b) { (void)a; (void)b; return -1; }
int fc_file_mkdir(const char* p) { (void)p; return -1; }
int fc_dir_open(const char* p) { (void)p; return -1; }
int fc_dir_next(int h, FcDirEntry* o) { (void)h; (void)o; return -1; }
int fc_dir_close(int h) { (void)h; return -1; }
int fc_file_free_kb(uint32_t* o) { (void)o; return -1; }
int fc_canvas_width(const FcCanvas* c) { (void)c; return 0; }
int fc_canvas_height(const FcCanvas* c) { (void)c; return 0; }
void fc_canvas_clear(FcCanvas* c, uint8_t g) { (void)c; (void)g; }
void fc_canvas_pixel(FcCanvas* c, int x, int y, uint8_t g) { (void)c; (void)x; (void)y; (void)g; }
uint8_t fc_canvas_get_pixel(const FcCanvas* c, int x, int y) { (void)c; (void)x; (void)y; return 15; }
void fc_canvas_fill_rect(FcCanvas* c, int x, int y, int w, int h, uint8_t g) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)g; }
void fc_canvas_rect(FcCanvas* c, int x, int y, int w, int h, int t, uint8_t g) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)t; (void)g; }
void fc_canvas_round_rect(FcCanvas* c, int x, int y, int w, int h, int r, int t, uint8_t g) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)r; (void)t; (void)g; }
void fc_canvas_line(FcCanvas* c, int x0, int y0, int x1, int y1, int t, uint8_t g) { (void)c; (void)x0; (void)y0; (void)x1; (void)y1; (void)t; (void)g; }
void fc_canvas_circle(FcCanvas* c, int x, int y, int r, int t, uint8_t g) { (void)c; (void)x; (void)y; (void)r; (void)t; (void)g; }
void fc_canvas_invert_rect(FcCanvas* c, int x, int y, int w, int h) { (void)c; (void)x; (void)y; (void)w; (void)h; }
void fc_canvas_bitmap_g4(FcCanvas* c, int x, int y, int w, int h, const uint8_t* d) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)d; }
int fc_text_draw(FcCanvas* c, int x, int y, int s, FcFontStyle st, uint8_t g, const char* u) { (void)c; (void)x; (void)y; (void)s; (void)st; (void)g; (void)u; return 0; }
int fc_text_width(int s, FcFontStyle st, const char* u) { (void)s; (void)st; (void)u; return 0; }
int fc_text_line_height(int s) { return s; }
int fc_text_draw_box(FcCanvas* c, FcRect b, int s, FcFontStyle st, uint8_t g, FcAlign a, const char* u) { (void)c; (void)b; (void)s; (void)st; (void)g; (void)a; (void)u; return 0; }
int fc_text_draw_wrapped(FcCanvas* c, FcRect b, int s, FcFontStyle st, uint8_t g, FcAlign a, int m, const char* u) { (void)c; (void)b; (void)s; (void)st; (void)g; (void)a; (void)m; (void)u; return 0; }
bool fc_text_has_glyphs(const char* u) { (void)u; return true; }
void* fc_app_malloc(size_t n) { (void)n; return NULL; }
void* fc_app_calloc(size_t n, size_t s) { (void)n; (void)s; return NULL; }
void* fc_app_realloc(void* p, size_t n) { (void)p; (void)n; return NULL; }
void fc_app_free(void* p) { (void)p; }
void fc_app_abort(void) { abort(); }
void fc_app_assert_func(const char* f, int l, const char* fn, const char* e) { (void)f; (void)l; (void)fn; (void)e; abort(); }

/* libgcc helpers (32-bit names that a 64-bit host libgcc does not have) */
void __adddf3(void);
void __adddf3(void) {}
void __ashldi3(void);
void __ashldi3(void) {}
void __ashrdi3(void);
void __ashrdi3(void) {}
void __divdf3(void);
void __divdf3(void) {}
void __divdi3(void);
void __divdi3(void) {}
void __divsf3(void);
void __divsf3(void) {}
void __eqdf2(void);
void __eqdf2(void) {}
void __extendsfdf2(void);
void __extendsfdf2(void) {}
void __fixdfdi(void);
void __fixdfdi(void) {}
void __fixdfsi(void);
void __fixdfsi(void) {}
void __fixunsdfsi(void);
void __fixunsdfsi(void) {}
void __floatdidf(void);
void __floatdidf(void) {}
void __floatsidf(void);
void __floatsidf(void) {}
void __floatunsidf(void);
void __floatunsidf(void) {}
void __gedf2(void);
void __gedf2(void) {}
void __gtdf2(void);
void __gtdf2(void) {}
void __ledf2(void);
void __ledf2(void) {}
void __lshrdi3(void);
void __lshrdi3(void) {}
void __ltdf2(void);
void __ltdf2(void) {}
void __moddi3(void);
void __moddi3(void) {}
void __muldf3(void);
void __muldf3(void) {}
void __muldi3(void);
void __muldi3(void) {}
void __nedf2(void);
void __nedf2(void) {}
void __negdf2(void);
void __negdf2(void) {}
void __subdf3(void);
void __subdf3(void) {}
void __truncdfsf2(void);
void __truncdfsf2(void) {}
void __udivdi3(void);
void __udivdi3(void) {}
void __umoddi3(void);
void __umoddi3(void) {}
void __unorddf2(void);
void __unorddf2(void) {}
