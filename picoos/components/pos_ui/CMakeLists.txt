# PicoOS canvas, drawing primitives and text. See include/pos_ui.h, include/pos_ui_sys.h
# and docs/03_design/M2_实施规格.md §5.
#
# All sources are plain C under logic/ (no ESP-IDF headers) and are host-tested by
# test_host/ through tools/run_host_tests.py. The only dependency is pos_core's
# mutex, which guards the glyph cache. third_party/stb_truetype.h is a verbatim copy
# of the archived firmware's main/font/stb_truetype.h (public domain / MIT).
# The fonts themselves (assets/fonts/*.ttf) are embedded and passed to
# pos_ui_font_init() by whoever owns start-up; this component does not embed them.
idf_component_register(
    SRCS
        "logic/pos_ui_canvas.c"
        "logic/pos_ui_utf8.c"
        "logic/pos_ui_font.c"
        "logic/pos_ui_text.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "logic" "third_party"
    PRIV_REQUIRES pos_core
)
