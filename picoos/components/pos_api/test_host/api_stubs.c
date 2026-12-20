/*
 * Link stand-ins for the host test of pos_api_symbols.c: every whitelisted
 * PicoOS function and compiler run-time helper gets a body, so the table links.
 * Only addresses matter; nothing here is called. Generated once by hand from the csv.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>

#include "pos_api.h"
#include "pos_api_sys.h"
#include "pos_ui.h"

bool pos_app_next_event(PosEvent* e, uint32_t t) { (void)e; (void)t; return false; }
bool pos_app_exit_requested(void) { return false; }
PosCanvas* pos_app_canvas(void) { return NULL; }
int pos_app_update(PosRefresh m, const PosRect* a) { (void)m; (void)a; return 0; }
uint32_t pos_app_millis(void) { return 0; }
void pos_app_sleep_ms(uint32_t ms) { (void)ms; }
bool pos_app_time(uint32_t* t) { (void)t; return false; }
uint32_t pos_app_random(void) { return 4; }
void pos_app_log(const char* f, ...) { (void)f; }
const char* pos_app_id(void) { return ""; }
int pos_app_dialog(const char* t, const char* b, const char* o, const char* c) { (void)t; (void)b; (void)o; (void)c; return 0; }
int pos_app_beep(uint32_t f, uint32_t ms) { (void)f; (void)ms; return 0; }
int pos_app_play(const PosNote* n, int c) { (void)n; (void)c; return 0; }
void pos_app_sound_stop(void) {}
int pos_file_open(const char* p, uint32_t f) { (void)p; (void)f; return -1; }
int pos_file_close(int h) { (void)h; return -1; }
int pos_file_read(int h, void* b, uint32_t n) { (void)h; (void)b; (void)n; return -1; }
int pos_file_write(int h, const void* b, uint32_t n) { (void)h; (void)b; (void)n; return -1; }
int pos_file_seek(int h, int32_t o, int w) { (void)h; (void)o; (void)w; return -1; }
int pos_file_sync(int h) { (void)h; return -1; }
int pos_file_stat(const char* p, PosFileStat* o) { (void)p; (void)o; return -1; }
int pos_file_remove(const char* p) { (void)p; return -1; }
int pos_file_rename(const char* a, const char* b) { (void)a; (void)b; return -1; }
int pos_file_mkdir(const char* p) { (void)p; return -1; }
int pos_dir_open(const char* p) { (void)p; return -1; }
int pos_dir_next(int h, PosDirEntry* o) { (void)h; (void)o; return -1; }
int pos_dir_close(int h) { (void)h; return -1; }
int pos_file_free_kb(uint32_t* o) { (void)o; return -1; }
int pos_canvas_width(const PosCanvas* c) { (void)c; return 0; }
int pos_canvas_height(const PosCanvas* c) { (void)c; return 0; }
void pos_canvas_clear(PosCanvas* c, uint8_t g) { (void)c; (void)g; }
void pos_canvas_pixel(PosCanvas* c, int x, int y, uint8_t g) { (void)c; (void)x; (void)y; (void)g; }
uint8_t pos_canvas_get_pixel(const PosCanvas* c, int x, int y) { (void)c; (void)x; (void)y; return 15; }
void pos_canvas_fill_rect(PosCanvas* c, int x, int y, int w, int h, uint8_t g) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)g; }
void pos_canvas_rect(PosCanvas* c, int x, int y, int w, int h, int t, uint8_t g) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)t; (void)g; }
void pos_canvas_round_rect(PosCanvas* c, int x, int y, int w, int h, int r, int t, uint8_t g) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)r; (void)t; (void)g; }
void pos_canvas_line(PosCanvas* c, int x0, int y0, int x1, int y1, int t, uint8_t g) { (void)c; (void)x0; (void)y0; (void)x1; (void)y1; (void)t; (void)g; }
void pos_canvas_circle(PosCanvas* c, int x, int y, int r, int t, uint8_t g) { (void)c; (void)x; (void)y; (void)r; (void)t; (void)g; }
void pos_canvas_invert_rect(PosCanvas* c, int x, int y, int w, int h) { (void)c; (void)x; (void)y; (void)w; (void)h; }
void pos_canvas_bitmap_g4(PosCanvas* c, int x, int y, int w, int h, const uint8_t* d) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)d; }
int pos_text_draw(PosCanvas* c, int x, int y, int s, PosFontStyle st, uint8_t g, const char* u) { (void)c; (void)x; (void)y; (void)s; (void)st; (void)g; (void)u; return 0; }
int pos_text_width(int s, PosFontStyle st, const char* u) { (void)s; (void)st; (void)u; return 0; }
int pos_text_line_height(int s) { return s; }
int pos_text_draw_box(PosCanvas* c, PosRect b, int s, PosFontStyle st, uint8_t g, PosAlign a, const char* u) { (void)c; (void)b; (void)s; (void)st; (void)g; (void)a; (void)u; return 0; }
int pos_text_draw_wrapped(PosCanvas* c, PosRect b, int s, PosFontStyle st, uint8_t g, PosAlign a, int m, const char* u) { (void)c; (void)b; (void)s; (void)st; (void)g; (void)a; (void)m; (void)u; return 0; }
bool pos_text_has_glyphs(const char* u) { (void)u; return true; }
void* pos_app_malloc(size_t n) { (void)n; return NULL; }
void* pos_app_calloc(size_t n, size_t s) { (void)n; (void)s; return NULL; }
void* pos_app_realloc(void* p, size_t n) { (void)p; (void)n; return NULL; }
void pos_app_free(void* p) { (void)p; }
void pos_app_abort(void) { abort(); }
void pos_app_assert_func(const char* f, int l, const char* fn, const char* e) { (void)f; (void)l; (void)fn; (void)e; abort(); }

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
