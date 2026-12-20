/*
 * Test app "缺接口": calls esp_restart(), which is not on the PicoOS symbol list.
 * Expected: the loader refuses it with "缺少接口 esp_restart" and nothing runs.
 * sdk/tools/pos_check_syms.py must report esp_restart for this ELF.
 */
#include "pos_api.h"

void esp_restart(void);  // ESP-IDF; deliberately not whitelisted

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    PosCanvas* c = pos_app_canvas();
    pos_canvas_clear(c, POS_GRAY_WHITE);
    pos_text_draw_box(c, (PosRect){ 0, 500, 684, 80 }, 40, PosFontBold, POS_GRAY_BLACK, PosAlignCenter,
                      "不应该看到这一页");
    pos_app_update(PosRefreshFull, NULL);
    esp_restart();
    return 0;
}
