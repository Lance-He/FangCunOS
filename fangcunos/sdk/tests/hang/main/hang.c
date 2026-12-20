/*
 * Test app "不退出": draws one line, then loops for ever without looking at
 * FcEventExit or fc_app_exit_requested(). Expected: 3 s after the middle key the
 * device restarts, and after the boot the desktop shows "测试：不退出 未响应，系统已重启".
 * The loop sleeps so the other tasks of core 1 keep running; it still never returns.
 */
#include "fc_api.h"

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    FcCanvas* c = fc_app_canvas();
    fc_canvas_clear(c, FC_GRAY_WHITE);
    fc_text_draw_box(c, (FcRect){ 0, 500, 684, 80 }, 40, FcFontBold, FC_GRAY_BLACK, FcAlignCenter,
                      "测试：不退出（按中键）");
    fc_app_update(FcRefreshFull, NULL);
    for (;;) fc_app_sleep_ms(100);
    return 0;
}
