# third_party

| 文件 | 来源 | 许可 |
| :--- | :--- | :--- |
| `stb_truetype.h` | v1.26，Sean Barrett（https://github.com/nothings/stb）。从留档 `firmware/main/font/stb_truetype.h` 原样拷贝，逐字节相同，未修改 | 公有领域或 MIT 二选一，原文在文件末尾 |

`logic/fc_ui_font.c` 以 `STBTT_STATIC` 编译它（符号不导出），内存走 `fc_ui_set_allocator()` 设定的分配函数。
stb_truetype 不检查字体内部偏移，只能用于可信字体（固件内置的 FangCunOS UI 字体）；
`fc_ui_font_init()` 只先检查了表目录不越界。
