# FangCunOS（方寸）

给 **小纸 Pico**（Read Pico，ESP32-S3 + 4.7 英寸墨水屏）写的第三方系统，配一个电脑端管理软件 **方寸**，两者之间用 **FCLink** 协议连接。

- **FangCunOS**（中文名“方寸”）：跑在设备上的系统。有桌面、设置、Wi-Fi、锁屏和睡眠、提示音，能从 TF 卡加载第三方应用，还能通过 Wi-Fi 升级自己。
- **方寸（电脑端）**：Windows 上的桌面软件。在局域网里找到设备、配对，然后远程看屏幕、点屏幕、装卸应用、看日志、升级固件。
- **FCLink**：电脑端和设备之间的连接方式和协议（局域网发现 + HTTP 接口），应用 SDK 的一键安装工具也用它。
- **应用 SDK**：用 C 写应用，编译成 ELF 并打包，一条命令通过 Wi-Fi 装到设备上。

> 底层驱动全部用官方开源驱动，原样拷贝、不做修改。系统层是自己写的。
> 这不是官方固件，也没有得到厂商的认可或支持。刷机前请先读完[安全须知](#安全须知必读)。

![设备界面](images/device_screens.png)

<p align="center"><sub>从左到右：桌面、设置、锁屏与睡眠、系统状态。都是从真机屏幕直接取的画面（16 级灰度）。</sub></p>

## 目录

- [当前状态](#当前状态)
- [硬件](#硬件)
- [FangCunOS](#fangcunos)
- [电脑端软件“方寸”（FCLink）](#电脑端软件方寸fclink)
- [应用 SDK](#应用-sdk)
- [安全须知（必读）](#安全须知必读)
- [编译](#编译)
- [装到设备上](#装到设备上)
- [版本号规则](#版本号规则)
- [工程目录](#工程目录)
- [致谢与许可](#致谢与许可)

## 当前状态

| 部分 | 版本 | 说明 |
| :--- | :--- | :--- |
| FangCunOS | 0.6.3 | 日常使用的功能都有了；还在继续开发 |
| 电脑端“方寸” | 0.4.1 | 免安装，直接运行 exe；目前只做了 Windows；工程目录是 `fclink/` |
| 应用接口（App API） | 1.0 | 白名单里 127 个符号（系统接口加常用 C 库函数） |

主机单元测试 7 组共 431 个用例；源码红线扫描 24 项；另有一套连真机跑的应用全流程测试（59 项）。

## 硬件

小纸 Pico 是 [MindReset（深圳思维重置科技）](https://github.com/MindReset) 做的墨水屏小设备，型号 `RDP-G01-W`。官方开源了固件和硬件资料。

| 部件 | 规格 |
| :--- | :--- |
| 主控 | ESP32-S3，双核 LX7 @ 240 MHz，Wi-Fi 2.4 GHz / BLE 5 |
| 闪存 | 16 MB（ZB25VQ128） |
| PSRAM | 8 MB Octal，120 MHz |
| 屏幕 | 4.7 英寸墨水屏 E0470A01，1216×684，297 PPI，16 级灰度，16 位并口 |
| 触摸 | CST836U，两点触摸，另有 3 个电容按键 |
| 电源管理 | CW32L010（保存屏幕 VCOM 标定值）+ SY7636A（屏幕电源） |
| IO 扩展 | FCA9555 |
| 加速度计 | SC7A20H |
| 充电 | LY4566-420 |
| 电池 | 2050 mAh 钴酸锂 |
| 其他 | 蜂鸣器、microSD 卡槽（1 位 SDMMC）、USB-C |
| 尺寸 / 重量 | 117.5 × 66.2 × 7.3 mm，91 g |

屏幕竖着用，系统里的画布是 684×1216。

## FangCunOS

### 能做什么

- **桌面**：应用图标、时间、电量、Wi-Fi 和电脑连接状态。
- **设置**：系统信息（运行、硬件、电源三页）、网络与连接（Wi-Fi，用屏幕键盘输入密码）、时间（联网自动对时）、锁屏与睡眠、声音（总开关、按键音、开关机音乐）。
- **锁屏和睡眠分开**：锁屏只是锁住屏幕，Wi-Fi 不断；超过设定时间没操作才进入睡眠。
- **电脑连接模式**：电脑端连着时，状态栏显示电脑图标，设备不会自动锁屏，也不会睡眠。
- **第三方应用**：应用放在 TF 卡的 `FangCun/apps/<应用 ID>/` 下，系统把它的 ELF 加载到 PSRAM 运行；每个应用有自己的数据目录。接口版本不对的应用不让运行；应用连续崩溃会被自动停用。
- **Wi-Fi 升级**：从电脑端推送新固件，设备上要按确认才开始；新固件连续 3 次启动失败就自动回到出厂槽里的版本。
- **异常诊断**：记录重启原因、看门狗现场和崩溃转储摘要，电脑端的日志页能看到。
- **界面字体**：基于开源的 ChillDuanSans（寒蝉端黑体）裁出常用汉字，改名为 “FangCunOS UI”。

<table>
<tr>
<td width="25%"><img src="images/device_home.png" alt="桌面"></td>
<td width="25%"><img src="images/device_settings.png" alt="设置"></td>
<td width="25%"><img src="images/device_lock_sleep.png" alt="锁屏与睡眠"></td>
<td width="25%"><img src="images/device_status.png" alt="系统状态"></td>
</tr>
<tr>
<td align="center">桌面</td>
<td align="center">设置</td>
<td align="center">锁屏与睡眠</td>
<td align="center">系统状态</td>
</tr>
</table>

### 分层

```
┌──────────────────────────────────────────────────────────┐
│  第三方应用（.app.elf，在 PSRAM 里运行）   内置桌面 desktop  │
├──────────────────────────────────────────────────────────┤
│  fc_api      给应用的接口，符号表由 api_symbols.csv 生成      │
├──────────────────────────────────────────────────────────┤
│  fc_services 应用加载、设置、网络、电源、声音、OTA、日志…     │
│  fc_link     联机服务（FCLink 协议的设备端，HTTP + UDP）      │
│  fc_ui       画布、字体、文字排版                              │
│  fc_core     线程、互斥、消息队列、定时器、日志                 │
├──────────────────────────────────────────────────────────┤
│  fc_hal      驱动抽象层：只有它能调官方驱动                    │
│  fc_guard    安全闸门：在链接期拦截危险的驱动函数               │
├──────────────────────────────────────────────────────────┤
│  vendor      官方驱动，从官方仓库逐字节拷贝，有哈希锁           │
├──────────────────────────────────────────────────────────┤
│  ESP-IDF v6.1                                             │
└──────────────────────────────────────────────────────────┘
```

| 组件 | 作用 |
| :--- | :--- |
| `vendor` | 10 个官方驱动组件，由 `tools/vendor_sync.py` 从官方仓库拷贝，`VENDOR.lock` 记录每个文件的 SHA-256，不允许手工修改 |
| `fc_guard` | 用链接器的 `--wrap` 拦住 12 个危险的驱动函数（写 PMU、改 VCOM 等），有的一律拒绝，有的按参数过滤；开机先自检，不通过就不点亮屏幕 |
| `fc_hal` | 屏幕、触摸、按键、电池、蜂鸣器、TF 卡的统一接口 |
| `fc_core` | 内核原语 |
| `fc_ui` | 画布和文字；字体从 `assets/fonts` 嵌入固件 |
| `fc_services` | 应用加载器、应用管理、设置（NVS）、Wi-Fi、电源和睡眠、声音、OTA、TF 卡、事件日志 |
| `fc_link` | 设备端联机服务：发现、配对、屏幕画面、远程点击、应用管理、日志、固件升级 |
| `fc_api` | 应用能调用的全部函数，生成成符号表供加载器解析 |
| `fc_test` | 主机单元测试框架：逻辑代码在电脑上编译测试，不用烧录 |

### 安全设计

这台设备的屏幕 VCOM 值是出厂时逐台标定、写在电源管理芯片里的。**写错一次，屏幕就可能永久损坏**。所以工程用三道手段保证系统绝不改写它：

1. **链接期拦截**：`fc_guard` 包住所有可能写 PMU 或改屏幕电源的官方驱动函数。即使上层代码写错，也调不到真正的驱动。
2. **源码红线扫描**：`tools/check_redlines.py` 检查 24 项，包括官方驱动没被改过、禁用的函数名没出现在别处、读 VCOM 的那一行只在一个地方、分区表和 sdkconfig 没有越界设置等。有一项失败就不算通过。
3. **只读装入**：开机从 PMU 读出出厂 VCOM，装进屏幕电源芯片；读不到就只在内存里用板级默认值，全程不写 PMU。

另外，系统不改刷新波形、不整片擦除闪存、不格式化 TF 卡、不清空 NVS，只用自己命名空间（`fangcun_*`）下的 NVS 键。

### 分区表

| 分区 | 偏移 | 大小 | 用途 |
| :--- | :--- | :--- | :--- |
| nvs | 0x9000 | 20 KB | 设置 |
| phy_init | 0xE000 | 4 KB | 射频校准 |
| factory | 0x10000 | 4 MB | 用 USB 烧进去的系统，也是升级失败时的退路 |
| storage | 0x410000 | 5 MB | 官方留下的数据区，不动 |
| otadata | 0x910000 | 8 KB | 记录从哪个槽启动 |
| ota_0 | 0x920000 | 3 MB | Wi-Fi 升级槽 |
| ota_1 | 0xC20000 | 3 MB | Wi-Fi 升级槽 |
| coredump | 0xF20000 | 64 KB | 崩溃转储 |

前 4 行和官方分区表一样，后 4 行是在官方表末尾的空闲区追加的，所以官方数据不受影响。

## 电脑端软件“方寸”（FCLink）

电脑端管理软件叫“方寸”（和系统同名，工程目录是 `fclink/`，程序文件是 `fclink.exe`），通过 FCLink 协议和设备连接。它用 Tauri 2 + React + TypeScript 写的，界面做成像素墨水屏风格的异形窗口：左边是照着实物画的设备，它的屏幕里是设备的实时画面（可以直接用鼠标点），右边是功能页。

### 找到设备并配对

打开方寸，它会在局域网里找设备。点“连接”，设备屏幕上会显示 6 位配对码，在电脑上输入就配好了。设备只保存令牌的哈希值，配对一次以后会自动连接。

![设备列表](images/fclink_devices.png)

### 概览

连上以后，左边设备图里是屏幕的实时画面，鼠标点哪儿就相当于在设备上点哪儿，下面的三个按键也能点。右边显示电量、Wi-Fi 信号、剩余内存、系统版本、应用接口版本、当前运行的分区、运行时间、上次重启的原因和当前运行的应用。

![概览](images/fclink_overview.png)

### 应用

列出设备上装的应用，能在设备上启动、停止、重新启用（崩溃被停用后）和卸载，卸载时可以选择连数据一起删。安装时选一个打包好的应用文件夹或 `.zip`（里面要有 `manifest.json`），电脑端上传后由设备校验再提交。这版固件不能运行的应用会标出来。

![应用](images/fclink_apps.png)

### 日志

实时看设备的运行日志，可以按级别过滤、按标签或内容搜索、暂停、保存到文件。“事件日志”和“旧事件日志”是设备记在 TF 卡上的事件记录，包括重启原因、看门狗和崩溃信息。

![日志](images/fclink_logs.png)

### 固件升级

选一个编译好的 `fangcunos.bin`，电脑端会先检查它是不是合法的固件、版本号是不是比设备上的新，再推送过去。设备屏幕上要按确认才会开始写入，写完自动重启。新固件起不来会自动回退。

![固件](images/fclink_firmware.png)

### 设置

界面倍数（像素风界面只用整数倍缩放，保证像素字清楚）；空闲自动断开，默认 10 分钟没操作就断开，断开后设备恢复正常的锁屏和睡眠。取消配对在设备列表里。

![设置](images/fclink_settings.png)

### FCLink 协议

| 用途 | 方式 |
| :--- | :--- |
| 发现设备 | UDP 7881 广播 |
| 控制 | HTTP 7880，路径 `/api/v1/…`，配对后带令牌 |
| 屏幕画面 | 自定义的 4 位灰度帧格式，用行程编码压缩 |
| 配对 | 设备屏幕显示 6 位码，设备只存令牌的 SHA-256 |

设备同时最多接受 4 个连接。

### 运行和编译电脑端

需要 Node.js 和 Rust 1.88 以上。

```powershell
cd fclink
npm install
npm run tauri dev
```

打包成免安装的 exe（工程里用的是 GNU 工具链 `1.88.0-x86_64-pc-windows-gnu`）：

```powershell
npm run tauri:build:gnu
```

`tools/make_shortcut.ps1` 可以在桌面建一个“方寸”快捷方式。

## 应用 SDK

应用用 C 写，用 ESP-IDF 编译成 ELF，由系统加载到 PSRAM 里运行。应用只能调用白名单里的符号，加载时有不在白名单里的就拒绝运行。SDK 在 [`fangcunos/sdk/`](fangcunos/sdk/README.md)，里面有工程模板和两个示例（`hello`、`sketch`）。

应用能用的接口（App API 1.0）：

- **事件和刷新**：取触摸、按键事件，把画布刷到屏幕，计时、随机数、日志
- **画布**：点、线、矩形、圆角矩形、圆、反色、16 级灰度位图
- **文字**：用系统字体画文字、自动换行、量宽度
- **对话框**：系统样式的确认框
- **声音**：蜂鸣器单音和音符序列
- **文件**：三个根目录——应用自己的数据目录、应用安装目录（`app:`）、共享目录（`shared:`）
- **C 库**：内存、字符串、`snprintf`、`qsort`、单双精度数学函数；`malloc` 等走应用自己的堆

工具：

| 工具 | 作用 |
| :--- | :--- |
| `fc_pack.py` | 由 `app.json` 和 `icon.png` 生成 `manifest.json` 和图标，打包成卡上的应用目录 |
| `fc_install.py` | 一条命令：检查、打包、通过 Wi-Fi 装到设备并启动 |
| `fc_check_syms.py` | 检查应用用到的符号是否都在白名单里 |
| `gen_sdk.py` | 生成可单独分发的 SDK 包 |

试一下示例（在 `fangcunos/` 下，先编译再安装；第一次会让你输入设备屏幕上的 6 位配对码）：

```powershell
powershell -ExecutionPolicy Bypass -File tools\idf.ps1 -C sdk\examples\hello build
```

```powershell
python sdk\tools\fc_install.py --app sdk\examples\hello
```

也可以在电脑端的应用页安装，或者把打包好的应用目录拷到 TF 卡的 `FangCun/apps/` 下。

## 安全须知（必读）

刷第三方系统有风险。请先理解下面这些，再决定要不要动手：

- **屏幕 VCOM 是出厂标定值，写错可能永久损坏屏幕。** FangCunOS 不会写它，也请不要自己改 `fc_guard`、红线扫描或 `vendor/` 来绕过这些保护。
- **不要改刷新波形。**
- **不要写闪存 0x0（引导程序），不要整片擦除闪存。** 本工程的脚本都不碰 0x0；分区表 0x8000 只有迁移脚本会写一次，写之前会先备份。
- **保管好备份。** 迁移脚本和烧录脚本写之前都会把要覆盖的内容（分区表页、系统分区）备份到 `fangcunos/backups/`，想回到官方固件时要用。
- **设备要醒着再烧录**：锁屏浅睡时 USB 串口不响应。
- 任何损坏后果自负。

## 编译

### 环境

- Windows 10/11
- [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/)。默认装在 `D:\ESP32-Tool\esp-idf-v6.1`；装在别处时设置环境变量 `FANGCUN_IDF_PATH`、`FANGCUN_IDF_TOOLS_PATH`、`FANGCUN_PYTHON_DIR`。
- Python 3.10 以上（工程里的脚本只用标准库）。
- 必须在 PowerShell 或 cmd 里编译，ESP-IDF 不支持在 Git Bash 下运行。

### 编译固件

```powershell
cd fangcunos
powershell -ExecutionPolicy Bypass -File tools\idf.ps1 build
```

产物是 `fangcunos\build\fangcunos.bin`（约 2.4 MB，不能超过 3 MB，否则放不进升级槽）。

### 提交前检查

```powershell
python tools\vendor_sync.py verify
```

```powershell
python tools\check_redlines.py
```

```powershell
python tools\run_host_tests.py
```

```powershell
python tools\gen_ui_font.py --check
```

```powershell
python tools\gen_api_symbols.py --check
```

依次是：官方驱动没被改过、红线扫描、主机单元测试、字体是最新的、接口符号表是最新的。仓库根目录的 `tools/test_all.py` 会把这些一起跑一遍。

## 装到设备上

第一次装分三步：迁移分区表 → 用 USB 烧录 → 以后都用电脑端走 Wi-Fi 升级。下面的命令都在 `fangcunos/` 下执行，先按上一节编译出 `build\fangcunos.bin`。用 USB-C 连上电脑，设备要醒着、停在桌面上。

### 1. 迁移分区表（每台设备只做一次）

先只检查，不写：

```powershell
powershell -ExecutionPolicy Bypass -File tools\migrate_partitions.ps1
```

它会握手设备，确认 0x8000 是官方原来的分区表、闪存末尾（0x910000 起）是空的、引导程序支持 OTA、新固件不超过 4 MB。全部通过后再写：

```powershell
powershell -ExecutionPolicy Bypass -File tools\migrate_partitions.ps1 -Write
```

脚本先把原来的分区表页（4 KB）和官方系统（0x10000 起 4 MB）备份到 `backups\`，再写新分区表和 FangCunOS，最后读回校验。它只能从官方分区表迁移一次，不碰引导程序（0x0）、NVS 和 storage。

### 2. 用 USB 烧录

```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1 -Write
```

只写 0x10000 的 factory 分区，写之前核对分区表、备份旧内容、检查版本号必须比上一次烧录的大，并清空 otadata 让设备从 factory 启动。

### 3. 以后用电脑端升级

在电脑端的“固件”页选新的 `fangcunos.bin`，设备上确认即可。

### TF 卡

系统只认 MBR + FAT32 的卡，不支持 exFAT 和 GPT，而且**系统自己从不格式化卡**。需要的话用脚本在电脑上准备：

```powershell
powershell -ExecutionPolicy Bypass -File tools\prepare_card.ps1 -DriveLetter G
```

不带参数只检查；加 `-Wipe` 才会抹掉整张卡，脚本会检查是不是 USB/SD 设备、是不是空卡，并要求你手动输入 `WIPE` 确认。

### 回到官方固件

迁移时备份的 `backups\factory_<时间>.bin` 就是原来的官方系统，用烧录脚本写回 0x10000 即可：

```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1 -Write -Restore backups\factory_<时间>.bin
```

新分区表的前 4 项和官方的一样，后面追加的分区官方系统用不到，所以不用改回分区表。也可以按官方仓库的说明重新烧录官方固件。

## 版本号规则

- 每次改动都要升版本号：大功能把第二段加 1、第三段归零；小功能、调整、修问题把第三段加 1。
- 每次烧录（USB 或 Wi-Fi）的版本号必须比上一次大，`tools/version_guard.py` 会检查，不通过就不烧。
- FangCunOS 的版本在 `fangcunos/CMakeLists.txt` 的 `PROJECT_VER`；电脑端的版本在 `fclink/package.json`、`fclink/src-tauri/Cargo.toml`、`fclink/src-tauri/tauri.conf.json` 三处，要一起改。

## 工程目录

```
.
├── fangcunos/                设备端系统
│   ├── components/           vendor、fc_guard、fc_hal、fc_core、fc_ui、fc_services、fc_api、fc_link、fc_test
│   ├── apps_builtin/desktop/ 内置桌面和设置
│   ├── main/                 开机装配
│   ├── assets/fonts/         界面字体（由脚本生成）
│   ├── sdk/                  应用 SDK、示例应用、打包和安装工具
│   ├── spikes/               早期的预研实验
│   ├── tools/                编译、烧录、迁移、检查脚本
│   └── partitions_16M.csv    分区表
├── fclink/                   电脑端工具（Tauri 2 + React）
│   ├── src/                  前端界面
│   ├── src-tauri/            Rust 后端
│   ├── tests/                连真机的端到端测试
│   └── tools/                截图、图标、快捷方式脚本
├── tools/                    仓库级测试脚本（test_all.py、device_apps_test.py）
└── images/                   README 用图
```

更细的说明见 [`fangcunos/README.md`](fangcunos/README.md)、[`fclink/README.md`](fclink/README.md)、[`fangcunos/sdk/README.md`](fangcunos/sdk/README.md)。

## 致谢与许可

- **官方驱动**：`fangcunos/components/vendor/` 拷贝自 [MindReset/read_pico_firmware](https://github.com/MindReset/read_pico_firmware)，Apache-2.0。其中的 epdiy 墨水屏驱动是 LGPL-3.0-or-later。各组件的许可文件原样保留在目录里。
- **硬件资料**：参考了 [MindReset/dot_open_platform](https://github.com/MindReset/dot_open_platform)。
- **界面字体**：ChillDuanSans（寒蝉端黑体）1.300，SIL OFL 1.1。按 OFL 要求改名为 “FangCunOS UI”，许可原文在 `fangcunos/assets/fonts/OFL.txt`。
- **电脑端像素字体**：Fusion Pixel、Ark Pixel、Cubic 11、Galmuri，都是 SIL OFL 1.1，许可原文在 `fclink/public/licenses/fonts/`。
- **框架**：[ESP-IDF](https://github.com/espressif/esp-idf)、[Tauri](https://tauri.app/)、[React](https://react.dev/)。

本项目自己的代码（`fangcunos/` 里 `vendor/` 以外的部分、`fclink/`、`tools/`）以 [Apache License 2.0](LICENSE) 发布，Copyright 2026 Lance-He。第三方部分仍按上面各自的许可证。

“小纸 Pico”“Read Pico” 是其厂商的产品名称，本项目与厂商没有关联。
