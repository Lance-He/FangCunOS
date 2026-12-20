/*
 * Test app "不退出": draws one line, then loops for ever without looking at
 * PosEventExit or pos_app_exit_requested(). Expected: 3 s after the middle key the
 * device restarts, and after the boot the desktop shows "测试：不退出 未响应，系统已重启".
 * The loop sleeps so the other tasks of core 1 keep running; it still never returns.
 */
#include "pos_api.h"

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    PosCanvas* c = pos_app_canvas();
    pos_canvas_clear(c, POS_GRAY_WHITE);
    pos_text_draw_box(c, (PosRect){ 0, 500, 684, 80 }, 40, PosFontBold, POS_GRAY_BLACK, PosAlignCenter,
                      "测试：不退出（按中键）");
    pos_app_update(PosRefreshFull, NULL);
    for (;;) pos_app_sleep_ms(100);
    return 0;
}
