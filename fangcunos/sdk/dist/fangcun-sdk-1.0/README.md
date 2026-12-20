# FangCunOS 应用 SDK（接口版本 1.0）

FangCunOS 应用是一个原生 ELF（`app.elf`），放在 TF 卡 `FangCun/apps/<id>/` 下，由系统从卡上加载到 PSRAM 运行。本目录提供头文件、工程模板、示例和打包工具。

> FangCunOS 原名 PicoOS（2026-12-20 改名）。接口 1.0 的内容和 PicoOS 时期的接口 0.4 相同，只是名字全部从 `pos_` / `POS_` / `Pos` 换成了 `fc_` / `FC_` / `Fc`（头文件 `pos_api.h` → `fc_api.h`，工具 `pos_pack.py` → `fc_pack.py` 等），应用 ID 的习惯前缀从 `com.picoos.` 换成 `com.fangcun.`。**为 PicoOS 编译的应用在 FangCunOS 上不能运行，要把源码里的名字换掉，用本 SDK 重新编译、重新安装。** 下文里“0.2 起”“0.3 起”“0.4 起”说的是这个接口在 PicoOS 时期哪一版加入的，1.0 全都包含。

## 目录

| 路径 | 内容 |
| :--- | :--- |
| `cmake/fc_app.cmake` | 应用工程模板（在 `project()` 之前 include） |
| `cmake/sdkconfig.app.defaults` | 应用工程的 sdkconfig 默认值 |
| `fc_app_stub/` | 组件：把 `fc_api.h`、`fc_ui.h` 放进头文件路径；它的函数体只用来让一次性的整机链接通过，不进 `app.elf` |
| `tools/fc_check_syms.py` | 列出 `app.elf` 的未定义符号，对照白名单 |
| `tools/fc_pack.py` | 由 `app.json` 生成 `manifest.json`（补 `api`、`target`、`elf_size`、`elf_crc32`、`icon`），由 `icon.png` 生成 `icon.g4` |
| `tools/gen_icons.py` | 用 Pillow 画示例和测试应用的 `icon.png`（`--check` 检查是否过期） |
| `tools/fc_install.py` | 一条命令：检查、打包、通过 Wi-Fi 装到设备上并启动（见“装到设备上”） |
| `tools/test_fc_install.py` | `fc_install.py` 的自测：对着本机的假设备跑，不需要真机 |
| `tools/gen_sdk.py` | 生成 SDK 发布包 `dist/fangcun-sdk-<接口版本>/` 和同名 zip（`--check` 检查是否过期） |
| `examples/hello`、`examples/sketch` | 示例应用 |
| `tests/bad_symbol`、`tests/hang`、`tests/crash` | 测试系统保护用的应用（缺接口、不退出、空指针） |

## 接口

应用只能用：

- `components/fc_api/include/fc_api.h`：事件、画布、刷新、时间、随机数、日志、退出、系统对话框和声音（0.3 起）、文件（0.4 起）；
- `components/fc_ui/include/fc_ui.h`：画布绘图和文字；
- 白名单 `components/fc_api/api_symbols.csv` 里的 C 库、数学函数、`malloc` 一族（分配在本次运行的应用堆里，退出时整块回收）和编译器运行时函数。

不在白名单里的符号，加载时会失败，菜单显示“缺少接口 <名字>”。没有硬件、FreeRTOS 接口；文件只能通过下面“文件”一节的接口读写。

说明：

- `fc_app_time()` 返回的是 **本地时间（UTC+8）** 换算出的秒数，不是 UTC。
- 应用崩溃（例如空指针）会使整机重启，开机后桌面提示“<名字> 异常退出”。

## 按键

屏幕下方三个键，加上电源键（接口 0.2 起）：

| 键 | 应用收到什么 | 应用该怎么做 |
| :--- | :--- | :--- |
| 左键短按 | `FcEventBack`（`key = FcKeyLeft`） | **返回上一步**：关掉对话框、离开子页面，回到上一层。已经在最外层时退出（从入口函数返回） |
| 左键长按 | `FcEventKeyLong`，`key = FcKeyLeft` | 应用自用，也可以不理 |
| 中键（短按、长按相同） | `FcEventExit`，`fc_app_exit_requested()` 变真 | 尽快从入口函数返回。3 秒内不返回，系统记下“未响应”并重启整机 |
| 右键短按 / 长按 | `FcEventKeyShort` / `FcEventKeyLong`，`key = FcKeyRight` | 完全归应用，系统不赋予任何含义 |
| 电源键 | 收不到 | 短按锁屏（醒来后应用收到 `FcEventResume`），长按关机 |

- **多层的应用**收到 `FcEventBack` 先回上一层，只有在最外层才退出。系统不替应用判断“是不是在最外层”。
- 中键是用户唯一一定能用的退出方法，应用拦不住。左键交给应用：不处理 `FcEventBack` 的应用（例如接口 0.1 的旧应用）按左键什么都不会发生，用户仍然可以按中键回桌面。
- 只有一层的应用（`examples/hello`、`examples/sketch`）收到 `FcEventBack` 就直接退出。
- 版本规则：系统只运行主版本相同、小版本不高于系统的应用。所以接口 1.0 的系统（FangCunOS 0.6.0 起）只运行接口 1.x 的应用；PicoOS 时期的 0.1 到 0.4 应用主版本不同，会被判为版本不兼容，不能启动；更高版本的应用在菜单里显示“需要升级系统”。

## 对话框（接口 0.3 起）

```c
int fc_app_dialog(const char* title, const char* body, const char* ok_label, const char* cancel_label);
```

系统画的模态框，风格和桌面一致：宽 560、居中，白底、3 像素黑边、圆角 16；标题 32 号粗体一行；正文 28 号常规，自动换行，最多 4 行，放不下的末尾显示 “…”；按钮高 72，两个按钮时左“取消”（灰边）、右“确定”（黑底白字），一个按钮时占满整行。按钮文字最多显示 6 个字。

```c
// 确认框：返回 FcDialogOk 或 FcDialogCancel
if (fc_app_dialog("归零？", NULL, "确定", "取消") == FcDialogOk) { ... }
// 只有一个按钮的提示：cancel_label 传 NULL
fc_app_dialog("已保存", "文件写到了卡上。", "知道了", NULL);
// 对话框返回后先看是否要退出
if (fc_app_exit_requested()) return 0;
```

- 只能在应用线程里调用（就是 `main` 所在的线程）。调用期间函数不返回，直到用户作答。
- 点按钮：按下时按钮反色（局部快刷），松手才算数；按下后滑出按钮就取消这次点击。
- 左键（Back）= 取消；只有一个按钮时 = 确定。右键和框外的触摸不起作用。
- 中键、锁屏到软睡、关机：对话框立刻关闭并返回 `FcDialogCancel`，同时 `fc_app_exit_requested()` 为真，应用应当尽快退出。
- 锁屏后唤醒：对话框自己重画。
- 打开和关闭都整屏刷新（Page），灰阶显示正确。框下面的像素由系统保存（不占应用堆），关闭时还原，**应用不需要重画**。
- 对话框打开期间到达的事件都被它取走，应用收不到。
- 示例：`examples/hello` 右键长按先问 “归零？”；`examples/sketch` 右键清空前先确认。

## 声音（接口 0.3 起）

```c
typedef struct { uint16_t freq_hz; uint16_t ms; } FcNote;    // freq_hz = 0 是休止
int  fc_app_beep(uint32_t freq_hz, uint32_t ms);
int  fc_app_play(const FcNote* notes, int count);
void fc_app_sound_stop(void);
```

蜂鸣器一次只能发一个方波音，没有音量。

- 调用立即返回，由系统的声音线程播放。新的调用替换本应用正在放的声音。
- 范围：音高 70–6000 Hz，每个音 10–2000 ms；`fc_app_play` 一次 1–256 个音。超出范围时返回负数，什么都不放。
- 旋律会被拷进系统内存，调用后数组可以立即释放。
- 用户在设置里关掉声音时，调用照样返回 0，但不出声。
- 开机、关机音乐不会被应用的声音打断；系统提示音（锁屏、通知、错误……）会替换应用的声音。
- 应用退出时，它的声音自动停止。
- 音与音之间想要断开，就自己插一个短休止（例如 `{0, 20}`），否则同音高的两个音会连成一个。

```c
fc_app_beep(1760, 40);                        // 短促的“嘀”
static const FcNote k_tune[] = {
    {523, 180}, {0, 20}, {659, 180}, {0, 20}, {784, 380},   // C5 E5 G5
};
fc_app_play(k_tune, sizeof(k_tune) / sizeof(k_tune[0]));
```

示例：`examples/hello` 每次加一时 `fc_app_beep`。

**安全边界：白名单防的是误用，不是恶意代码。** 原生代码能直接读写寄存器和内存，绕过任何检查。只安装自己信任的应用。

## 文件（接口 0.4 起）

应用只能看到卡上的三个目录，路径的写法决定是哪一个：

| 路径写法 | 实际目录 | 权限 |
| :--- | :--- | :--- |
| `name.txt`、`sub/name.txt` | `/sdcard/FangCun/data/<id>/` | 读写。所有应用都有；第一次打开文件时自动创建。更新应用时保留，卸载时可以选择一起删 |
| `app:name.png` | `/sdcard/FangCun/apps/<id>/`（安装目录） | 只读 |
| `shared:book.txt` | `/sdcard/FangCun/shared/` | 读写。`app.json` 里要写 `"permissions": ["files.shared"]`，否则返回 `FcFileErrDenied` |

```c
int f = fc_file_open("save.dat", FC_FILE_WRITE | FC_FILE_CREATE | FC_FILE_TRUNC);
if (f >= 0) {
    fc_file_write(f, &state, sizeof(state));
    fc_file_sync(f);
    fc_file_close(f);
}
// 读：返回读到的字节数，0 是文件结束，负数是错误
f = fc_file_open("save.dat", FC_FILE_READ);
if (f >= 0) {
    int n = fc_file_read(f, &state, sizeof(state));
    fc_file_close(f);
}
// 列目录（"" 是根目录本身）
int d = fc_dir_open("");
FcDirEntry e;
while (fc_dir_next(d, &e) == 1) fc_app_log("%s %lu", e.name, (unsigned long)e.size);
fc_dir_close(d);
```

规则：

- **路径**：不超过 127 字节；用 `/` 分段，每段 1–63 字节；不能以 `/` 开头或结尾，不能有 `.`、`..` 或空段；不能有 `\ : * ? " < > |` 和控制字符（`:` 只能出现在 `app:`、`shared:` 前缀里）。不合规则返回 `FcFileErrPath`。空字符串只在 `fc_dir_open` 和 `fc_file_stat` 里合法，表示根目录本身。
- **数量**：同时最多打开 4 个文件和 1 个目录，超出返回 `FcFileErrTooMany`。应用结束时（正常退出、被关闭）系统关闭它打开的所有文件。
- **大小**：一次读写不超过 1 MB（`FC_FILE_IO_MAX`），大的自己分几次；单个文件不超过 2 GB。
- **子目录**：`fc_file_open` 不会自动建上级目录，先用 `fc_file_mkdir`（一次建一层）。
- **没有卡或卡被拔出**：返回 `FcFileErrNoCard`；其他底层错误返回 `FcFileErrIo`；卡满返回 `FcFileErrNoSpace`。
- **线程**：只在应用线程里调用，系统不为多线程加锁。
- **写完要 `fc_file_sync` 或 `fc_file_close`**，否则断电时数据可能还在缓存里。
- 函数除了特别说明的，都返回 `FcFileErr`（0 成功，负数错误）。

应用崩溃时整机会重启，没写回卡的内容会丢；要紧的状态（例如存档）写完就 `fc_file_sync`。系统在“软睡后开机”时会把应用重新启动（M5），应用自己用文件接口保存和恢复界面状态。

示例：`examples/hello` 启动时从 `count.txt` 读出计数，退出时写回；读写失败照常运行，界面上显示“未保存”。

## 写一个应用

最小工程（参照 `examples/hello`）：

```
myapp/
  CMakeLists.txt
  app.json
  icon.png          (必须，96x96，见“图标规范”)
  main/
    CMakeLists.txt
    myapp.c
```

`CMakeLists.txt`：

```cmake
cmake_minimum_required(VERSION 3.22)
include(<到 sdk 的路径>/cmake/fc_app.cmake)
project(myapp)
fc_app_elf(myapp)
```

`main/CMakeLists.txt`：

```cmake
idf_component_register(SRCS "myapp.c" PRIV_REQUIRES fc_app_stub)
```

入口函数照常写 `int main(int argc, char* argv[])`：模板编译时把它改名为 `app_main`（`fc_api.h` 开头写的入口），`argv[0]` 是应用 id。返回值记入事件日志。

`app.json`（源文件；打包工具据此生成卡上的 `manifest.json`，并填上 `api`、`target`、`elf_size`、`elf_crc32`）：

```json
{
  "id": "com.example.myapp",
  "name": { "zh": "我的应用", "en": "My App" },
  "version": "1.0.0",
  "author": "me",
  "description": "一句话说明",
  "stack_kb": 16,
  "heap_kb": 64
}
```

## 图标规范

每个应用都**必须**有 `icon.png`。没有图标，`fc_pack.py` 拒绝打包（`--allow-missing-icon` 只给测试用：不写图标，桌面显示默认图标）。

| 项 | 规定 |
| :--- | :--- |
| 尺寸 | **正好 96 × 96 像素**。打包时不缩放，尺寸不对就拒绝，免得缩放把线条糊掉 |
| 安全区 | 主体画在中间 80 × 80 里（四边各留 8 像素）。系统不加边框，留白就是边距 |
| 颜色 | 只用 4 级灰：**0 黑、5 深灰、10 浅灰、15 白**，背景白（15）。透明像素按白处理 |
| 线条 | 黑线至少 **4 像素**宽（最细 3）；灰色只用于面，不用于线（细灰线在墨水屏上会断） |
| 面积 | 黑色面积不超过图标的一半（大块黑色残影重） |
| 禁止 | 照片、渐变、抖动网点、小于 24 像素高的文字 |
| 风格 | 简单的线条图形，一眼能认出是什么；建议和系统图标一样用 4 像素黑线 |

96 × 96 网格示意（每格 8 像素，共 12 × 12 格）：最外一圈格子（第 1 行、第 12 行、第 1 列、第 12 列）保持白色，是边距；中间 10 × 10 格（80 × 80 像素，坐标 8..87）是画图的地方。4 像素黑线正好是半格宽。

打包时 `fc_pack.py`：

- 有透明通道先合成到白底，转灰度，每个像素取 {0, 5, 10, 15} 里最近的一级；
- 离 4 级灰都超过 1 级的像素多于 5% 时给出警告（原图不是按 4 级灰画的，上屏效果会和原图不同），不报错；
- 写出 `icon.g4`（96 × 96，每字节 2 个像素，偶数 x 在低半字节，共 4608 字节），并在 `manifest.json` 写 `"icon": {"file": "icon.g4", "size": 96, "crc32": "<十六进制>"}`。

系统第一次读图标时检查 CRC；不对就在这次运行里一直当作没有图标（显示默认图标），事件日志记 `icon invalid <id>`。没有 `icon` 字段的旧包，只要 `icon.g4` 正好 4608 字节，照样使用，不检查 CRC。

示例和测试应用的图标由 `python sdk/tools/gen_icons.py` 生成，可以照着它的画法用 Pillow 画自己的图标。

## 构建、检查、打包

前提：FangCunOS 工程已构建过一次（`managed_components/espressif__elf_loader` 由组件管理器取得），ESP-IDF v6.1 环境可用。

一次编全部示例和测试应用（在 `fangcunos/` 下）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build_apps.ps1
```

只编部分：`-Only hello,sketch`；清掉旧构建：`-Clean`。脚本对每个应用：

1. `idf.py build`，得到 `build/<name>.app.elf`；
2. `python sdk/tools/fc_check_syms.py build/<name>.app.elf`：不在白名单上的符号会列为 `MISSING`（`tests/bad_symbol` 应当报 `esp_restart`，其余应用应当 0 个）；
3. `python sdk/tools/fc_pack.py --app <应用目录> --elf build/<name>.app.elf --out build/sdcard/FangCun/apps`。

结果在 `fangcunos/build/sdcard/FangCun/apps/<id>/`：`app.elf`、`manifest.json`、`icon.g4`。

## 装到设备上（Wi-Fi，推荐）

设备打开“设置 → 电脑连接”，和电脑在同一个 Wi-Fi。编译好以后一条命令：

```powershell
python sdk/tools/fc_install.py --app sdk/examples/hello
```

它会：

1. 找到 `<应用>/build/*.app.elf`（或用 `--elf` 指定），用 `fc_check_syms.py` 检查接口，再用 `fc_pack.py` 打包；
2. 在局域网里找设备（UDP 7881 广播）。只有一台时直接用；有多台时列出来，用 `--device-id` 选；广播被路由器挡住时用 `--host <设备上显示的 IP>`；
3. **第一次用要配对**：设备屏幕上出现 6 位配对码，在终端里输入。令牌存在 `%APPDATA%\fangcun-sdk\token.json`（其他系统是 `~/.config/fangcun-sdk/token.json`），以后不用再配对；改名前存在 `picoos-sdk` 目录里的令牌，第一次运行时会复制过来；工具不打印令牌。配对前设备要解锁并停在桌面；
4. 设备正在运行这个应用时先停止，然后上传、提交（设备检查 manifest）；
5. 启动它。不想启动加 `--no-launch`。

| 参数 | 作用 |
| :--- | :--- |
| `--app <目录>` | 应用目录（有 `app.json`） |
| `--elf <文件>` | 指定 ELF，默认取 `<应用>/build/` 里最新的 `*.app.elf` |
| `--host ip[:端口]` | 直接指定设备，端口默认 7880 |
| `--device-id <12 位>` | 有多台设备时选哪一台 |
| `--no-launch` | 只安装，不启动 |
| `--repair` | 忽略保存的令牌，重新配对 |

- 远程启动、停止要 FangCunOS 0.5.0 起。旧固件上应用照样装上，工具提示到设备桌面上手动打开。
- 这版固件跑不了的应用（例如要求更高的接口版本）也会装上，但不启动，工具打印设备给的原因，退出码 1。
- 退出码：0 成功；1 失败（原因已打印）；2 没找到设备。
- 自测（不需要设备）：`python sdk/tools/test_fc_install.py`。

FCLink 的“应用”页也能安装、启动、停止、卸载（卸载时可以勾“同时删除数据”）。

## SDK 发布包

```powershell
python sdk/tools/gen_sdk.py
```

生成 `sdk/dist/fangcun-sdk-<接口版本>/` 和同名 zip：头文件（`include/`）、`cmake/`（含 `elf_loader.cmake` 和它的 Apache-2.0 许可证）、`tools/`、`fc_app_stub/`、`examples/`、本文件、`api_symbols.csv`、`VERSION`。发布包不依赖 FangCunOS 源码树：解压后照常 `idf.py -C examples/hello build`（需要 ESP-IDF v6.1）。改了头文件、工具或示例后重新生成；`--check` 在发布包过期时以退出码 1 结束。

## 拷到 TF 卡

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\copy_apps.ps1 -DriveLetter G
```

不带 `-Write` 只检查（盘必须是可移动盘、FAT32），列出将要拷贝的内容；确认后加 `-Write` 才拷贝，只替换 `FangCun\apps\<id>\` 这几个目录。脚本不格式化、不删除其他文件。
