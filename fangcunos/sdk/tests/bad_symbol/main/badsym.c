/*
 * Test app "缺接口": calls esp_restart(), which is not on the FangCunOS symbol list.
 * Expected: the loader refuses it with "缺少接口 esp_restart" and nothing runs.
 * sdk/tools/fc_check_syms.py must report esp_restart for this ELF.
 */
#include "fc_api.h"

void esp_restart(void);  // ESP-IDF; deliberately not whitelisted

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    FcCanvas* c = fc_app_canvas();
    fc_canvas_clear(c, FC_GRAY_WHITE);
    fc_text_draw_box(c, (FcRect){ 0, 500, 684, 80 }, 40, FcFontBold, FC_GRAY_BLACK, FcAlignCenter,
                      "不应该看到这一页");
    fc_app_update(FcRefreshFull, NULL);
    esp_restart();
    return 0;
}
