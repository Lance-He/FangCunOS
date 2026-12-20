/*
 * Test app "崩溃": draws one line, waits 1 s, then writes through a null pointer.
 * Expected: the CPU faults, the device restarts, and after the boot the desktop
 * shows "测试：崩溃 异常退出".
 */
#include <stdint.h>

#include "fc_api.h"

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    FcCanvas* c = fc_app_canvas();
    fc_canvas_clear(c, FC_GRAY_WHITE);
    fc_text_draw_box(c, (FcRect){ 0, 500, 684, 80 }, 40, FcFontBold, FC_GRAY_BLACK, FcAlignCenter,
                      "测试：1 秒后崩溃");
    fc_app_update(FcRefreshFull, NULL);
    fc_app_sleep_ms(1000);
    fc_app_log("writing through a null pointer");
    volatile uintptr_t address = 0;  // volatile: the compiler must not see the null
    *(volatile uint32_t*)address = 0xDEADu;
    return 0;
}
