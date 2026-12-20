/*
 * Test app "崩溃": draws one line, waits 1 s, then writes through a null pointer.
 * Expected: the CPU faults, the device restarts, and after the boot the desktop
 * shows "测试：崩溃 异常退出".
 */
#include <stdint.h>

#include "pos_api.h"

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    PosCanvas* c = pos_app_canvas();
    pos_canvas_clear(c, POS_GRAY_WHITE);
    pos_text_draw_box(c, (PosRect){ 0, 500, 684, 80 }, 40, PosFontBold, POS_GRAY_BLACK, PosAlignCenter,
                      "测试：1 秒后崩溃");
    pos_app_update(PosRefreshFull, NULL);
    pos_app_sleep_ms(1000);
    pos_app_log("writing through a null pointer");
    volatile uintptr_t address = 0;  // volatile: the compiler must not see the null
    *(volatile uint32_t*)address = 0xDEADu;
    return 0;
}
