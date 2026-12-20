# FangCunOS

给“小纸 Pico”（Read Pico，ESP32-S3 墨水屏阅读器）做的新系统。中文名“方寸”，原名 PicoOS（2026-12-20 改名，
改名后的第一版是 0.6.0；名字由来和跟着改的名字见 [`docs/README.md`](../docs/README.md) 的“改名说明”）。

本文最初写于里程碑 **M0**（基线工程、安全闸门和两个预研实验：ELF 加载到 PSRAM 运行；PSRAM 执行时墨水屏刷新是否欠载）。
环境、同步官方驱动、红线扫描、编译和烧录的做法沿用至今；M1 以后各里程碑做了什么，见 `docs/03_design/` 下的实施规格和验收记录。

- 设计依据：[`docs/03_design/FangCunOS_技术方案.md`](../docs/03_design/FangCunOS_技术方案.md)
- M0 唯一实现依据：[`docs/03_design/M0_实施规格.md`](../docs/03_design/M0_实施规格.md)
- 底层驱动只用官方驱动，逐字节拷贝自 `../firmware`（官方固件仓库，只作留档），不做任何修改。

> ## ⚠ 动手之前先读规格第 2 节“不可违反的规则”
>
> 屏幕电源参数（面板 VCOM）出厂时逐机标定并写在 PMU 里，**任何改写都会永久损坏硬件**，且无法恢复。
> 本工程用三道手段防止误改：
>
> 1. `components/fc_guard/`：链接期 `--wrap` 拦截 12 个危险驱动函数，有的一律拒绝，有的按参数过滤；
>    开机先跑闸门自检，不通过就不点亮屏幕。
> 2. `tools/check_redlines.py`：源码红线扫描，提交前必须全部 PASS。
> 3. 只读装入：开机从 PMU 读出出厂 VCOM 再装入屏幕电源芯片；读不到就只在内存里用板级默认值，**全程不向 PMU 写入**。
>
> 另外：不得修改或在 `../firmware`、`../dot_open_platform` 里新建任何文件；
> `components/vendor/` 只能由 `tools/vendor_sync.py` 生成；不移植官方的出厂标定页；
> 不开安全启动和 Flash 加密；PSRAM 温度调优必须保持关闭。

## 目录

```
fangcunos/
├── CMakeLists.txt          工程入口（MINIMAL_BUILD，vendor 目录作为额外组件目录）；PROJECT_VER 是固件版本号
├── sdkconfig.defaults      真机配置：以官方为底
├── sdkconfig.ci            仅验证能否编过（80 MHz 默认时序）
├── partitions_16M.csv      分区表：官方的 4 行原样在前，M4 起在末尾追加 otadata / ota_0 / ota_1 / coredump
├── components/
│   ├── vendor/             10 个官方组件 + VENDOR.lock（校验锁），禁止手工编辑
│   ├── fc_guard/           安全闸门（--wrap 拦截 + 策略 + 自检）
│   ├── fc_hal/             驱动抽象层（只有它和 fc_guard 能碰官方驱动）
│   ├── fc_core/            内核原语（线程、互斥、消息队列、定时器、日志）
│   ├── fc_ui/              画布、字体、文字
│   ├── fc_services/        系统服务（应用加载、设置、网络、电源、声音、OTA 等）
│   ├── fc_api/             给应用的接口：头文件、api_symbols.csv、生成的符号表
│   ├── fc_link/            联机服务（FCLink 的设备端）
│   └── fc_test/            主机测试框架
├── apps_builtin/desktop/   内置桌面
├── main/                   开机装配；main/m1/ 是 M1 测试固件（CONFIG_FANGCUN_BOOT_M1_TESTS 打开时才编）
├── assets/fonts/           界面字体（由 tools/gen_ui_font.py 生成，不手工编辑）
├── sdk/                    应用 SDK：工程模板、打包和安装工具、示例应用（见 sdk/README.md）
├── spikes/hello_app/       预研①被加载的 ELF 程序（独立 IDF 工程）
├── backups/                烧录时自动留下的应用分区备份
└── tools/
    ├── idf.ps1             调用 ESP-IDF v6.1 的封装（固定版本，不受机器上其它 IDF 影响）
    ├── flash_app.ps1       烧录：只写应用分区，先核对分区表并备份
    ├── version_guard.py    烧录前检查版本号比上一次大；flash_history.csv 是烧录记录
    ├── migrate_partitions.ps1  M4 的一次性分区表迁移（见 M4 设计第 3 节）
    ├── serial_log.py       抓串口日志（只读）
    ├── vendor_sync.py      同步 / 校验官方驱动
    ├── check_redlines.py   红线扫描
    ├── run_host_tests.py   主机单元测试
    ├── gen_api_symbols.py  由 api_symbols.csv 生成符号表
    ├── gen_ui_font.py      生成界面字体
    ├── build_apps.ps1      编译并打包示例和测试应用
    ├── copy_apps.ps1       把打包好的应用拷到 TF 卡（不格式化）
    ├── prepare_card.ps1    准备 TF 卡（默认卷标 FANGCUN）
    └── sound_preview.py    生成提示音试听页
```

## 环境

- ESP-IDF **v6.1**，安装在 `D:\ESP32-Tool\esp-idf-v6.1`，工具目录 `D:\ESP32-Tool\.espressif-v6.1`。
  装在别处时，设置环境变量 `FANGCUN_IDF_PATH`、`FANGCUN_IDF_TOOLS_PATH`、`FANGCUN_PYTHON_DIR` 覆盖。
- Python 3.10（`tools/*.py` 只用标准库）。
- 编译必须在 PowerShell 或 cmd 里进行：ESP-IDF 拒绝在 Git Bash / MSYS 下运行。

下文命令都在 `E:\Project\pico\fangcunos` 目录下执行：

```powershell
cd E:\Project\pico\fangcunos
```

## 同步官方驱动

检查 `components/vendor/` 是否与锁文件一致（重算每个文件的 SHA-256；多文件、少文件、内容不同都算失败）：

```powershell
python tools\vendor_sync.py verify
```

官方仓库更新后重新同步。要求 `../firmware` 是干净的 git 仓库（`git status` 无改动），否则拒绝执行；
脚本只读取 `../firmware`，会先删除 `components/vendor/` 下的 10 个组件目录再重新拷贝，并重写 `VENDOR.lock`：

```powershell
python tools\vendor_sync.py sync
```

同步后跑一遍红线扫描，并把 `VENDOR.lock` 的变化（commit、文件哈希）作为一次独立的改动审查。

## 红线扫描

```powershell
python tools\check_redlines.py
```

逐条打印 `PASS` / `FAIL` / `WARN`，有 `FAIL` 时退出码非零。检查内容（规格 5.4 节）：

1. `components/vendor/` 与 `VENDOR.lock` 一致。
2. `../firmware` 的 HEAD 等于锁文件里的 commit（不等只告警），且留档仓库没有本地改动。
3. 规格 2.3 列出的禁用标识符不出现在 `fc_guard`、`vendor`、构建目录以外的源码里（`.md` 只告警）。
4. 开机装入 VCOM 的那一处调用只能出现在 `main/app_main.c`，且只有一行。
5. `fc_guard` 与官方源码的一致性，全部从 C 源码解析：板级默认 VCOM、IO 扩展器方向配置值、
   PMU 命令白名单、`--wrap` 符号表、每个 wrapper 的签名与官方头文件原型。
6. `sdkconfig.defaults` 保留 PSRAM 温度调优关闭；没有开启安全启动和 Flash 加密。
7. `partitions_16M.csv` 与官方逐字节相同。
8. 不存在 `vcom_setup.*`（出厂标定页）和 `main/factory/`。

想对一份拷贝做检查（例如验证脚本本身），用 `--root <目录>` 和 `--firmware <目录>`。

## 编译

先编预研①要加载的 ELF，再把产物拷到 `main/m0/assets/`（不拷也能编，内嵌路径会显示 `SKIP`）：

```powershell
powershell -ExecutionPolicy Bypass -File tools\idf.ps1 -C spikes\hello_app build
```

```powershell
Copy-Item spikes\hello_app\build\hello.app.elf main\m0\assets\hello.app.elf
```

编 FangCunOS：

```powershell
powershell -ExecutionPolicy Bypass -File tools\idf.ps1 build
```

产物是 `build\fangcunos.bin`，必须小于 4 MB（应用分区 `factory` 大小为 `0x400000`）。查看大小：

```powershell
powershell -ExecutionPolicy Bypass -File tools\idf.ps1 size
```

只想验证能否编过、不关心真机时序时，用 CI 配置（另起一个构建目录，不影响上面的结果）：

```powershell
powershell -ExecutionPolicy Bypass -File tools\idf.ps1 -B build_ci -D SDKCONFIG=build_ci\sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.ci" build
```

编译前后各跑一次 `python tools\check_redlines.py`。

---

## 从 PicoOS 升级到 FangCunOS

- **第一次只能用 USB 烧录**（下面的 `flash_app.ps1`）。PicoOS 0.5.0 及以前的 Wi-Fi 升级只接受工程名 `picoos`，而现在的工程名是 `fangcunos`，产物是 `build\fangcunos.bin`。烧上 0.6.0 以后，后续版本可以照常用 FCLink 做 Wi-Fi 升级。
- **设置不会丢。** 新固件开机时做一次迁移：把 NVS 里 `picoos_cfg`、`picoos_net`、`picoos_apps`、`picoos_link` 四个命名空间的键复制到 `fangcun_cfg`、`fangcun_net`、`fangcun_apps`、`fangcun_link`：只复制新命名空间里还没有的键，已有的不覆盖。每个命名空间全部复制成功后，才在单独的命名空间 `fangcun_mig` 里记下完成标记；失败了下次开机重试，中途断电也安全。旧键不删，不擦除。
- **TF 卡目录改名。** 开机、热插拔、关机失败后重新挂载，这三种挂载卡的时候都会做：
  - 没有 `/FangCun` 时，把 `/PicoOS` 整体改名为 `/FangCun`。
  - 两个都有时合并一层：`/PicoOS` 下的每一项，`/FangCun` 里没有就搬过去；同名的目录再往下看一层，没有的搬，有的保留。已存在的一律不覆盖。
  - 然后把 `data/com.picoos.<x>` 改名为 `data/com.fangcun.<x>`（后者已存在时不动）。
  - 旧的 `/PicoOS` 不删，合并后可能留下空目录或冲突的项，要自己清理。每个目录最多处理 64 项，超出的跳过。不格式化。
- **旧应用要重新编译。** 应用接口从 0.4 升到 1.0，接口名从 `pos_` 变成 `fc_`。卡上 PicoOS 时期装的应用会被判为版本不兼容，不能启动；用新 SDK 重新编译后再装（见 `sdk/README.md`）。
- **电脑端换成 FCLink。** 旧的 PicoLink 发现不了新固件。
- **环境变量改名。** `PICOOS_IDF_PATH`、`PICOOS_IDF_TOOLS_PATH`、`PICOOS_PYTHON_DIR`、`PICOOS_HOST_CC` 改成 `FANGCUN_` 开头，设过的要跟着改。

---

## 🔴 烧录（需要设备所有者本人确认后才做）

> ### 只写应用分区，地址 `0x10000`
>
> - **只用 `tools\flash_app.ps1`**。它只把 `build\fangcunos.bin` 写到应用分区 `0x10000`。
> - **不写 `0x0`**、**不擦除**（不用 `erase-flash`）、**不改分区表**、**不烧 bootloader**。
> - **不要用 `idf.py flash`**：它会连同 bootloader（`0x0`）和分区表（`0x8000`）一起写。
> - FangCunOS 与官方固件的分区表逐字节相同，所以两者都只需要写应用分区就能互相切换；
>   NVS 等数据分区不动，官方固件保存的设置在刷回后仍在。
> - 屏幕 VCOM 存在 PMU（独立的 CW32 芯片）里，不在 ESP32 的 Flash 上，烧录本身不会碰到它；
>   能碰到它的只有运行起来的固件，这正是 `fc_guard` 要防的。

先确认 `python tools\check_redlines.py` 全部 PASS、编译通过，然后把设备用 USB 接上并开机：

```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1
```

不带 `-Write` 时脚本只做下面的第 1、2 步，只读设备、不写任何东西，用来确认设备和分区表没问题。确认后再执行真正的烧录：

```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1 -Write
```

带 `-Write` 时脚本按顺序做五件事，任何一步失败就停下，不会继续写：

1. 找到设备（USB `VID 303A / PID 1001`）并握手（只读）。也可以用 `-Port COM6` 指定端口。
2. 读出设备上的分区表，必须与本工程的逐字节相同，否则拒绝写入。
3. 把设备当前的应用分区（4 MB）备份到 `backups\app_<时间>.bin`。
4. 把 `build\fangcunos.bin` 写到 `0x10000` 并校验。
5. 抓开机串口日志到 `build\boot_log.txt`，直到出现 `M1: done`（用 `-Until` 可以换成别的标记）。

真机验收至少要看到闸门两次自检都通过（`wrapped=20`）和 `panel VCOM loaded from PMU (... mV)`。
如果闸门自检失败，固件会停在只响应电源键的状态、不点亮屏幕：这时直接刷回备份，再排查闸门。

单独抓一段串口日志（只读，不复位设备）：

```powershell
python tools\serial_log.py --port COM6 --seconds 30 --out build\log.txt
```

### 刷回之前的固件

烧录时自动留下的备份就是设备原来的应用分区，原样写回即可（已于 2026-12-14 实际执行过备份，写回流程尚未实际执行）：

```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1 -Write -Restore backups\app_20261214_224736.bin
```

没有备份时才需要自己编译官方固件。**不要在 `..\firmware` 里直接编译**（会在留档仓库里生成 `build/` 等文件），
先克隆到留档以外的目录，再在克隆里编译，然后用 `-Restore` 写入克隆目录下的 `build\Read_Pico.bin`：

```powershell
git clone --no-hardlinks E:\Project\pico\firmware E:\Project\pico\official_build
```

```powershell
powershell -ExecutionPolicy Bypass -File tools\idf.ps1 -C E:\Project\pico\official_build build
```

### 设备连不上时

- 换一根 USB Type-A（标准 USB）数据线；对设备再做一次睡眠和唤醒；重启后重试（官方 README 的建议）。
- 进入下载模式：开机状态下，电源键短按两次（间隔不超过 1.2 秒），第三次按住至少 3 秒（PMU 文档）。
  下载模式只是让 ESP32 停在 ROM 下载程序，仍然只用上面的 `app-flash`。

---

## 验证等级

交付说明里如实标注：`未编译` / `已编译` / `已烧写未验证启动` / `真机已验证`。
