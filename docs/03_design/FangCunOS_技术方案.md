# FangCunOS 技术方案

| 项 | 内容 |
| :--- | :--- |
| 版本 | v0.3（M0、M1 已在真机验证；M2 改为“开机画面、桌面与 TF 卡应用启动”的纵向切片，按键约定按用户 2026-12-15 的要求修订） |
| 日期 | 2026-12-15 |
| 硬件 | 小纸 Pico（Read Pico，`RDP-G01-W`） |
| 依据 | 官方固件 `MindReset/read_pico_firmware @ 6a247cc`（本地 `firmware/`）、[硬件手册](../01_hardware/小纸Pico_硬件详细资料.md)、Flipper Zero / TreaderOS / Espressif elf_loader 公开资料（见附录） |
| 说明 | 2026-12-20 定名：系统 FangCunOS（中文名“方寸”）、API 前缀 `fc_`、TF 卡目录 `/FangCun`。此前的暂定名是 PicoOS、`pos_`、`/PicoOS`，见 [docs/README.md](../README.md) 的“改名说明”。包后缀 `.pap` 仍是暂定名 |

文中凡标注 **【已核对】** 的结论来自本次对源码或官方文档的直接阅读；标注 **【待验证】** 的是需要在真机上做实验才能定论的假设，对应的实验已排进开发计划。

---

## 0. 结论摘要

1. **分五层**：官方驱动（原样）→ 驱动抽象层 HAL → 内核原语 → 系统服务 → APP。结构与 Flipper Zero 一一对应（`lib` → `furi_hal` → `furi` → `services` → `applications`）。
2. **官方驱动一行不改**。把 `firmware/components/` 下的驱动原样拷进新工程的 `vendor/` 目录并锁定校验和；`firmware/` 仓库本身只作留档。
3. **屏幕电源参数只读**，用五道闸门强制：不移植出厂标定页、链接期拦截危险函数、HAL 的 PMU 命令白名单、APP 符号白名单、CI 扫描。任何一层被绕过，下一层仍然拦得住。
4. **用户 APP 是原生 ELF 程序**，放在 TF 卡 `/FangCun/apps/<appid>/`，由乐鑫官方组件 `espressif/elf_loader` 加载到 PSRAM 运行。这是与 Flipper `.fap` 相同的技术路线，且该组件已支持 ESP32-S3 从 PSRAM 执行、从 SD 卡流式加载。
5. **一次只运行一个前台 APP**，退出时整块回收内存和资源。安装 = 把包解到 TF 卡专属目录；卸载 = 原子改名进回收区再删除；列表 = 扫描目录读清单文件。
6. **手机传输留好接口**：所有安装来源（TF 卡拷贝、以后的 Wi-Fi / 蓝牙）都只负责把 `.pap` 包放进 `inbox/`，后面走同一条安装流水线。
7. 最大的技术风险有两个，都排在第一个里程碑里验证：`elf_loader` 在 ESP-IDF v6.1 上的兼容性；PSRAM 上执行 APP 代码与墨水屏刷新争抢 PSRAM 带宽。

---

## 1. 目标与范围

### 1.1 需求对应

| 你的要求 | 本方案的落点 |
| :--- | :--- |
| 底层驱动用官方驱动程序 | 第 6.1 节：官方组件原样引入，不修改 |
| 屏幕电源参数已写入 PMU，不得更改 | 第 4 章：硬件安全设计 |
| 把底层驱动抽象为驱动层 | 第 6.2 节：HAL 接口清单与并发规则 |
| APP 层是一套新 OS，驱动硬件并加载用户程序 | 第 5、7、8 章：架构、系统服务、APP 框架 |
| 读取 TF 卡专属文件夹里的 APP 并自动列出 | 第 9.2、9.3 节：目录约定与扫描 |
| 可以打开 APP | 第 9.4 节：加载与运行 |
| 可以在 OS 里删除 APP | 第 9.6 节：卸载 |
| 后期用手机传输 APP | 第 12 章：传输接口预留 |

### 1.2 第一阶段不做的事

- 不做多 APP 同时运行、不做后台 APP。
- 不做手机端传输、不做应用商店、不做固件在线升级（只留接口）。
- 不做内存隔离沙箱。原生 APP 与系统同权，第一阶段把第三方 APP 视为“用户自己信任的代码”（理由与补救见 9.7 和第 10 章）。
- 不改波形、不改屏幕时序、不改 `sdkconfig.defaults` 里与 120 MHz Flash / PSRAM 相关的配置。

---

## 2. 现状分析：官方固件

### 2.1 结构【已核对】

```
firmware/
├── components/                 ← 驱动与板级支持（本方案的“官方驱动”）
│   ├── read_pico/              板级 BSP：I2C、IO 扩展、屏电源轨、EPD 时序、TF 卡、蜂鸣器、Flash HPM
│   ├── read_pico_pmu/          CW32L010 PMU 协议主机端
│   ├── epdiy/                  墨水屏驱动（上游 v2.0.0 裁剪 fork，LGPL-3.0-or-later）
│   ├── e0470_epaper_waveform/  面板波形表与裁剪
│   ├── continuous_du/          连续 DU（触摸跟手）
│   ├── cst836u/ sc7a20h/ fca9555/ sy7636a/   芯片驱动
│   ├── pwm_audio/              PWM 音频
│   └── read_pico_transfer/ read_pico_search/ Wi-Fi 传书、拼音检索（上层功能组件）
└── main/                       ← 演示应用层
    ├── app_main.c              开机装配
    ├── app/                    事件循环 app_loop.c、页面注册表、页面契约 app.h
    ├── apps/                   演示页（注册表里 16 项）
    ├── display.c sleep.c settings.c   刷屏封装、锁屏睡眠、NVS 设置
    ├── ui/ font/ book/ factory/       UI 原语、TTF 字形缓存、图书、出厂自检与 VCOM 标定
```

### 2.2 官方应用模型的特点

- 页面是编译进固件的静态表（`app_registry.c` 的 `s_apps[]`），加页必须重新编译烧录。
- 整个系统是**单任务超级循环**：主任务每 5 ms 轮询一次触摸，按键路由、切页、刷屏、锁屏、字体重试都在这一个循环里。
- 页面直接往 4bpp 帧缓冲画，用返回值（`APP_REDRAW_AREA / PAGE / FULL`）告诉主循环用哪种波形刷屏。

这个模型对演示固件足够，但做不了“运行时加载 APP”：没有服务边界、没有资源归属、没有稳定接口。

### 2.3 读代码得到的关键约束【已核对】

这些是决定架构的硬事实，后面的设计都围绕它们。

| # | 事实 | 出处 | 对设计的影响 |
| :-: | :--- | :--- | :--- |
| 1 | 面板 VCOM 存在 PMU 维护页 `0xFE00`；主机开机用 `VCOM_GET (0x0510)` 读一次，经 `epd_set_vcom` 装入屏电源芯片的易失寄存器。唯一会调用 `VCOM_SET (0x0511)` 的是 `main/factory/vcom_setup.c` | `app_main.c`、`read_pico_pmu.c`、`AGENTS.md` | “装入出厂值”是正常流程，必须保留；“改写 PMU 里的值”必须从工程里彻底消失 |
| 2 | `FACTORY_DEFAULT (0x0505)` 只恢复 RAM 开关，不改 VCOM 和维护页 | PMU 协议文档 `llms-full_zh_cn.md` | 该命令不伤硬件，但第一阶段仍不放行（最小权限） |
| 3 | IO 扩展器的输出影子变量 `ioe_output` 是无锁的静态变量；屏电源使能 `SY_EN`、`VCOM_EN`、屏 `MODE/XOE`、触摸复位 `TP_RST` 共用它 | `read_pico_board.c` 的 `ioe_set()` / `board_set_ctrl()` | **多线程下会出现读改写竞争，可能把 `VCOM_EN` 错误地写回高电平**。官方单任务没这个问题；FangCunOS 是多线程，必须加一把板级锁（见 6.3） |
| 4 | PMU 主机驱动的快照、序号、事件队列都是模块内静态状态，无锁 | `read_pico_pmu.c` | PMU 只能由一个线程访问 |
| 5 | epdiy 的渲染线程固定在两个核上各一个，最高优先级，刷新时逐行读 PSRAM 帧缓冲；别的核抢 PSRAM 带宽会触发欠载保护（降到 12 MHz 并重刷） | `epdiy/src/render.c`、`display.c` 的 `guard_draw_result()` | APP 代码在 PSRAM 里执行，刷新期间不能让它猛读写 PSRAM（见 14 章风险 R2） |
| 6 | epdiy 高层状态占 PSRAM 约 1.66 MB（前缓冲、后缓冲各 416 KB，差分缓冲 832 KB）；连续 DU 另占 832 KB，官方是开机即分配 | `epdiy/src/highlevel.c`、`continuous_du.h` | 连续 DU 改为按需分配，省出 0.8 MB 给 APP |
| 7 | 屏电源轨空闲 8 秒自动下电；`VCOM_EN` 只在扫描期间打开 | `display.c`、`read_pico_board.c` | 这套门控逻辑原样保留，放进 HAL |
| 8 | 默认锁屏档位是“关机”（PMU 拉低 `ESP_EN`，主机完全断电） | `settings.h` | 每次解锁都是冷启动，APP 必须能自己保存和恢复状态 |
| 9 | 内置字体只是界面用字的子集，完整中文字库在 TF 卡上 | `gen_builtin_font.py`、`sdcard/README.md` | APP 名称可能缺字，需要兜底（见 9.3） |
| 10 | 分区表：`factory` 4 MB @ `0x10000`，`storage` FAT 5 MB，之后约 6.9 MB 未分配 | `partitions_16M.csv` | 第一阶段沿用同一张表，可与官方固件互刷而不擦除 |

---

## 3. 参考框架调研

### 3.1 Flipper Zero【已核对：官方文档 `AppsOnSDCard.md`、`AppManifests.md`、源码目录】

| Flipper 的做法 | 要点 |
| :--- | :--- |
| 分层 | `lib`（驱动库）→ `furi_hal`（硬件抽象）→ `furi`（线程、消息队列、发布订阅、服务注册表 record）→ `applications/services`（常驻服务）→ 应用 |
| 常驻服务 | `gui`、`input`、`storage`、`loader`、`notification`、`power`、`desktop`、`dialogs`、`rpc`、`cli`、`bt`、`locale` 等，每个服务一个线程，通过 record 名字互相查找 |
| 外部应用 `.fap` | 本质是带元数据的 ELF。加载器把它从 SD 卡拷进 RAM、做重定位、用符号表填入固件函数地址，然后启动 |
| 清单 | 嵌在 ELF 里：魔数、清单版本、API 主次版本、硬件目标 ID、栈大小、应用版本、名称、图标 |
| API 版本 | 固件对外开放的函数列在 `api_symbols.csv`。删除函数或改签名升主版本，新增升次版本。加载器要求应用的**主版本与固件一致** |
| 兼容性 | 应用缺符号就拒绝运行，不会带病启动 |
| 目录 | 应用、应用数据、应用资源分三个目录存放 |

值得照搬的：分层与服务划分、record 机制、`api_symbols.csv` 版本管理、“缺符号即拒绝”。
不适合照搬的：Flipper 是 128×64 单色 LCD、五向键，GUI 模型要按墨水屏重做（刷新慢、要选波形、要管残影）。

### 3.2 TreaderOS【已核对：其 `DESIGN.md`、`APP_GUIDE.md`】

同一块硬件上已有的开放应用系统，直接可比。

| 项 | TreaderOS 的做法 | 对本方案的启发 |
| :--- | :--- | :--- |
| 应用语言 | JavaScript（QuickJS-ng），声明式“积木”界面，不让应用画像素 | 沙箱好、门槛低，但与 Flipper 路线不同，且画面自由度低 |
| 运行模型 | 一次一个应用，切走即整块释放（墓碑机制），无后台 | **采纳** |
| 应用内存 | 开机从 PSRAM 一次划出固定“应用区”，每个应用都用这一块，不受碎片影响 | **采纳**（见 5.4） |
| 包格式 | `.tpk`（zip），放进 `Apps/.inbox/` 自动安装 | **采纳** inbox 流水线 |
| 安装目录 | `Apps/<id>/code/<hash>/`、`data/`、`cache/`；`current` / `previous` 两个版本，新版连续崩溃自动回退 | 第一阶段简化为单版本，崩溃防护采纳 |
| 卸载 | 询问是否保留数据 | **采纳** |
| 权限 | 清单声明，按路径前缀隔离（`data:`、`books:`、`card:`） | **采纳**路径前缀 |
| 实测数据 | QuickJS 使固件增大约 0.65 MB；空应用运行时约 160 KB；打开一个应用 18–34 ms | 作为脚本运行时的成本参考 |
| 教训 | TF 卡上大量小文件极慢；写文件先写 `.part` 再改名 | **采纳** |

### 3.3 Espressif `elf_loader`【已核对：组件 README、Kconfig、`idf_component.yml`、`esp_elf_adapter.c`、CHANGELOG】

- 版本 2.1.0（2026-11-02 发布），支持目标含 `esp32s3`，声明依赖 `idf >= 4.4.3`。
- README 明确写明 “ESP32-S3, support running ELF in PSRAM”，配置项 `CONFIG_ELF_LOADER_LOAD_PSRAM`（有 PSRAM 时默认开）。
- 在 S3 上的实现：代码段从 PSRAM 堆分配（`MALLOC_CAP_SPIRAM`），通过指令总线别名地址执行，加载后用 `esp_cache_msync()` 同步缓存。
- 2.1.0 新增 `esp_elf_relocate_source()`：从文件按需读取做重定位，不必把整个 ELF 先读进内存，README 的示例就是从 SD 卡加载。
- 接口：`esp_elf_init` → `esp_elf_relocate_source` → `esp_elf_request`（调入口）→ `esp_elf_finalize` → `esp_elf_deinit`。
- 符号解析：固件用 `esp_elf_register_symbol()` 注册符号表（`ESP_ELFSYM_EXPORT`）；内置的 libc 表和 ESP-IDF 表可分别用 `CONFIG_ELF_LOADER_LIBC_SYMBOLS`、`CONFIG_ELF_LOADER_ESPIDF_SYMBOLS` 关掉。
- APP 的编译：CMake 宏 `project_elf()`，参数为 `-nostartfiles -nostdlib -fPIC -shared -e app_main -fvisibility=hidden`，产物 `xxx.app.elf`（已 strip）。
- 支持 C++ 静态构造；不负责 C++ 异常和 RTTI。
- 崩溃定位：可生成带调试信息的 `.debug` 伴随文件，用自带脚本在电脑上把崩溃地址还原成源码行。

Tactility（另一个受 Flipper 启发的 ESP32 系统，README 自述“可从 SD 卡加载用原生 C/C++ SDK 编译的应用”）的待办清单里直接引用了 `esp-iot-solution` 的 issue，可推断它用的也是这个加载器。这说明该路线已有项目在实际使用。

---

## 4. 硬件安全设计

### 4.1 先分清“装入”和“改写”

屏电源芯片 SY7636A 的 VCOM 寄存器是易失的，每次上电都要由主机把数值装进去。官方流程是：从 PMU 读出出厂值 → `epd_set_vcom()` → 写入 SY7636A。**这一步必须做，而且只能用 PMU 里读出来的值做。** 它不是“更改屏幕电源参数”。

真正的禁区是下面这些：

| 禁止项 | 对应函数 / 命令 | 后果 |
| :--- | :--- | :--- |
| 改写 PMU 中的出厂 VCOM | `read_pico_pmu_vcom_set()`、PMU 命令 `0x0511` | 出厂逐机标定值丢失，无法恢复 |
| 改写 SY7636A 的 VLDO、放电、上电延时、VCOM 控制方式 | `sy7636a_set_vldo()`、`sy7636a_set_discharge()`、`sy7636a_set_poweron_delay()`、`sy7636a_set_vcom_manual()`、`read_pico_toggle_vcomctl()` | 高压轨时序或电压异常 |
| 给屏装入非出厂的 VCOM 值 | 用任意数值调用 `epd_set_vcom()` | 长期使用损伤面板 |
| 修改波形表、让 `VCOM_EN` 常开 | `waveforms/*.h`、绕过轨空闲门控 | 画面压黑、面板损伤、失去保修 |
| 改 IO 扩展器方向或极性 | `fca9555_set_config()`、`fca9555_set_inversion()`（BSP 内部的正常调用除外） | 可能把电源状态检测脚打成输出 |
| 蜂鸣器空闲时 `GPIO2` 为高或 50% 占空比 | 绕过官方蜂鸣器驱动直接操作 PWM | 线圈持续通流发热 |
| 开启 PSRAM 温度调优 | `SPIRAM_TIMING_TUNING_POINT_VIA_TEMPERATURE_SENSOR` | 开机断言、无限重启 |

### 4.2 五道闸门

| 闸门 | 位置 | 手段 | 拦截对象 |
| :-: | :--- | :--- | :--- |
| G1 | 源码 | 不移植 `main/factory/vcom_setup.c`（出厂标定页）；新工程里没有任何对禁用函数的调用 | 自己写错 |
| G2 | 链接期 | 用链接器 `--wrap` 把 4.1 表中的函数替换成“记录日志并返回 `ESP_ERR_NOT_ALLOWED`”的桩。官方驱动源码不改，但驱动之外的任何代码调用这些函数都只会拿到错误码。`--wrap` 只改写跨目标文件的调用，驱动内部的初始化流程不受影响，这正是需要的效果 | 以后有人加了调用 |
| G3 | 运行期（HAL） | PMU 命令走白名单：`__wrap_read_pico_pmu_cmd()` 先查表，表外命令直接拒绝。`epd_set_vcom()` 只接受“本次开机从 PMU 读到的值”，其它数值拒绝 | 运行时构造的命令 |
| G4 | APP 接口 | 开放给 APP 的符号表是白名单，不含任何驱动、I2C、GPIO、Flash、NVS 符号。APP 引用了表外符号会重定位失败，拒绝启动 | 第三方 APP 误用底层接口 |
| G5 | CI | 脚本扫描：`vendor/` 的校验和必须与锁文件一致；`api_symbols.csv` 不得出现 `read_pico_`、`sy7636a_`、`fca9555_`、`epd_`、`i2c_`、`gpio_` 等前缀；单元测试断言被包裹的函数返回拒绝 | 评审漏看 |

M1 起 G2 增加两类包裹（共 20 个符号，见 [M1_实施规格.md](M1_实施规格.md) 第 4 节）：`sy7636a_init`、`fca9555_init` 只允许成功一次；板级初始化完成后调用 `fc_guard_seal()`，此后 I2C 总线句柄、屏电源芯片句柄、IO 扩展器句柄都取不到，也不能再往总线上加设备。这堵住了 M0 复核发现的“绕开被包裹的函数、直接拿总线自己拼命令”的路径。

`read_pico_pmu_cmd(code, payload, len)` 是 PMU 驱动公开接口里唯一能发送任意命令码的入口【已核对 `read_pico_pmu.h`】，所以白名单卡在这一个函数上就够了。

G3 的 PMU 命令白名单（第一阶段）：`PING`、`GET_EXTENDED_INFO`、`HOST_READY`、`TIME_SYNC`、`TIME_GET`、`ALARM_SET`、`ALARM_GET`、`BATTERY_SAMPLE`、`LED_SET`、`LED_OVERRIDE_CLEAR`、`ACTION_PREPARE / COMMIT / CANCEL`、`SHUTDOWN_READY`、`HOST_SOFT_SLEEP`、`HOST_REQUEST_OFF`、`HOST_REQUEST_RESET`、`EVENTS_CLEAR_ALL`、`CONFIG_GET`、`VCOM_GET`、`MAINT_GET_INFO`。
不在表内：`VCOM_SET`（永久禁止）；`CONFIG_FACTORY_DEFAULT`、`BATTERY_SET_PROFILE`、四个 `CONFIG_SET_*`、`CLEAR_DIAGNOSTICS`、`RTC_RAW`（以后确有需要再逐个评审放行）。

### 4.3 VCOM 读不到时怎么办

官方固件在 VCOM 未标定时进入标定页让用户输入并写入 PMU。FangCunOS **不提供这条路**：重试 3 次仍读不到，就只在内存里使用板级默认值 1290 mV（官方开机图阶段也是用这个值），在状态栏和设置页显示警告，提示用户刷回官方固件处理。全程不向 PMU 写入。

### 4.4 需要如实说明的边界

G4 防的是“误用”，防不住“恶意”。原生 APP 与系统运行在同一地址空间，一个蓄意构造的 APP 可以不经符号表直接操作外设寄存器。要真正防住只能换成有沙箱的运行时（见第 10 章）。第一阶段的对策是：首次运行第三方 APP 时弹确认；后续可加包签名。

---

## 5. 总体架构

### 5.1 分层

```
┌────────────────────────────────────────────────────────────────────────┐
│ L4  APP                                                                │
│     内置 APP（编进固件）：桌面、应用管理、设置、硬件检测                │
│     用户 APP（TF 卡 /FangCun/apps/，原生 ELF）                         │
├──────────────── 稳定接口：fc_api（符号白名单 + 版本号）───────────────┤
│ L3  系统服务（每个服务一个线程，通过 record 名字查找）                 │
│     gui · input · storage · power · loader · appmgr                    │
│     notification · settings · dialogs · （后期：transfer）             │
├────────────────────────────────────────────────────────────────────────┤
│ L2  内核原语 fc_core                                                   │
│     thread · mutex · message queue · pubsub · record · timer · log     │
│     check（断言与崩溃记录）· app 内存区                                │
├────────────────────────────────────────────────────────────────────────┤
│ L1  驱动抽象层 fc_hal   +  安全闸门 fc_guard                           │
│     hal_display · hal_touch · hal_power · hal_storage · hal_imu        │
│     hal_buzzer · hal_led · hal_rtc · hal_board（板级锁、设备信息）     │
├────────────────────────────────────────────────────────────────────────┤
│ L0  官方驱动（原样）+ ESP-IDF v6.1 / FreeRTOS                          │
│     read_pico · read_pico_pmu · epdiy · e0470_epaper_waveform          │
│     continuous_du · cst836u · sc7a20h · fca9555 · sy7636a · pwm_audio  │
└────────────────────────────────────────────────────────────────────────┘
```

依赖规则：只能向下依赖，且不能跨层。APP 只能看到 `fc_api`；服务只能调 HAL，不能直接 include 官方驱动头文件；只有 HAL 和 `fc_guard` 能 include `vendor/` 里的头文件。这条规则用 CMake 的 `PRIV_REQUIRES` 强制，违反就编不过。

与 Flipper 的对应关系：

| Flipper | FangCunOS |
| :--- | :--- |
| `lib/`（驱动库） | `components/vendor/`（官方驱动） |
| `targets/f7/furi_hal` | `fc_hal` |
| `furi` | `fc_core` |
| `applications/services` | `fc_services` |
| `applications/main`、`settings`、`system` | `apps_builtin/` |
| `applications_user` → `.fap` | TF 卡上的用户 APP |
| `api_symbols.csv` | `fc_api/api_symbols.csv` |
| `lib/flipper_application`（ELF 加载） | `loader` 服务 + `espressif/elf_loader` |
| `fbt` / `ufbt` | `sdk/`（CMake 模板 + 打包工具） |

### 5.2 工程目录

```
E:\Project\pico\
├── firmware/                 官方仓库，留档不动
├── dot_open_platform/        官方仓库，留档不动
├── docs/                     文档
└── fangcunos/                ← 新工程
    ├── CMakeLists.txt
    ├── sdkconfig.defaults    继承官方配置，只追加不改动 120 MHz / HPM / PSRAM 项
    ├── partitions_16M.csv    第一阶段与官方完全一致
    ├── components/
    │   ├── vendor/           官方驱动原样拷贝 + VENDOR.lock（上游 commit 与每个文件的 SHA-256）
    │   ├── fc_guard/         安全闸门
    │   ├── fc_hal/           驱动抽象层
    │   ├── fc_core/          内核原语
    │   ├── fc_ui/            画布、字体、基础控件
    │   ├── fc_services/      系统服务
    │   └── fc_api/           对 APP 公开的头文件、api_symbols.csv、生成的符号表
    ├── apps_builtin/         内置 APP
    ├── main/                 只做开机装配
    ├── sdk/                  给 APP 开发者：CMake 模板、打包脚本、示例 APP
    └── tools/                符号表生成、vendor 校验、红线扫描、主机侧单元测试
```

为什么“拷贝”而不是直接引用 `../firmware/components`：留档仓库保持独立、随时可以整体替换成新版本对比；新工程自带全部依赖，换台机器也能编；锁文件能发现任何人对驱动的无意改动。升级官方驱动 = 重新拷贝 + 更新锁文件 + 跑一遍回归。

`main/` 下的 `display.c`、`sleep.c`、`settings.c`、`app/app_config.h`、`ui_kit.c`、`ttf_font.c`、`ui_gesture.c` 不属于驱动，但沉淀了大量调好的参数（轨空闲 8 秒、每 14 次软刷升一次 GC16、欠载降频、睡前外设收口顺序）。这部分**移植进 HAL 和服务层，行为保持不变**，许可是 Apache-2.0，移植时保留版权声明。

### 5.3 线程模型

| 线程 | 核 | 优先级 | 职责 | 独占的资源 |
| :--- | :-: | :-: | :--- | :--- |
| `epd_prep` ×2（epdiy 自带） | 0 / 1 | 最高 | 刷新期间喂行数据 | — |
| `gui` | 0 | 高 | 帧缓冲、视图栈、合成、刷屏策略 | epdiy 高层状态、帧缓冲、字形缓存 |
| `input` | 0 | 高 | 触摸中断、去抖、手势、三键识别 | 触摸芯片 |
| `power` | 0 | 中高 | PMU 事件泵、电池、锁屏与睡眠状态机 | PMU 驱动 |
| `storage` | 0 | 中 | TF 卡挂载、插拔检测、文件接口 | SD 驱动 |
| `loader` | 0 | 中 | APP 启动、退出、资源回收、应用扫描与安装 | ELF 加载器 |
| 前台 APP 主线程 | 1 | 低 | APP 自己的事件循环 | — |

要点：
- 每个无锁的官方驱动只归一个线程所有（对应 2.3 的第 3、4 条）。其它线程要数据就发消息或读快照。
- 系统服务都在 0 核且优先级高于 APP。APP 即使死循环，输入、界面、电源键仍然响应，系统能把它结束掉。
- 触摸从“5 ms 轮询”改为“`TP_INT` 中断唤醒”，空闲时 CPU 可以真正停下来。

### 5.4 内存预算（8 MB PSRAM）

| 用途 | 预算 | 说明 |
| :--- | :--- | :--- |
| epdiy 帧缓冲与差分缓冲 | 1.66 MB | 固定【已核对】 |
| 字形缓存与字体工作区 | 0.5–1.0 MB | 【待验证】，内存紧张时可清 |
| 系统服务、图标缓存、应用清单 | 0.4 MB | |
| Wi-Fi / 网络栈（后期，按需） | 0.5 MB | 不用时不占 |
| **APP 区**（一次一个 APP） | **3.0 MB** | 开机一次性划出，含 APP 代码、数据、堆 |
| 连续 DU 状态（按需） | 0.83 MB | 只有申请“手写模式”的 APP 才分配，从 APP 区扣 |
| 余量 | 约 0.5–1.0 MB | |

APP 区做法：开机后从 PSRAM 最大连续块里一次划出 3 MB，之后每个 APP 都只在这一块里分配。APP 调用的 `malloc / free` 被符号表映射到这块区域的分配器，APP 退出时整块作废，**不存在 APP 内存泄漏拖垮系统的问题**，也不受堆碎片影响。清单里的 `heap_kb` 是申请值，超过剩余就拒绝启动并提示。

内部 RAM（512 KB）留给 epdiy 的 DMA 缓冲与查找表、中断、各服务线程栈。APP 线程栈默认 8 KB，超过 16 KB 的栈放 PSRAM。

### 5.5 Flash 分区

第一阶段原样沿用官方 `partitions_16M.csv`。好处：只烧 `0x10000` 的应用镜像就能在官方固件与 FangCunOS 之间来回切换，不用擦除；内置 FAT 分区挂载为 `/int`，放系统配置和无卡时的最小数据。

`storage` 分区之后还有约 6.9 MB 未分配空间，留给以后的在线升级双槽位或资源分区。届时需要更新分区表，但现有分区的偏移可以不动。

### 5.6 开机流程

```
1. hal_board_init()          I2C 总线恢复 → IO 扩展器 → 墨水屏 → TF 卡探测 → 加速度计 → PMU 握手 HOST_READY → 触摸
2. 只读装入 VCOM             PMU VCOM_GET 重试 3 次 → epd_set_vcom()（见 4.3）
3. fc_core 初始化            record 表、日志、崩溃标记检查（上次是不是某个 APP 崩了）
4. 启动服务                  settings → storage → power → input → gui（显示开机图）→ notification → loader
5. 扫描应用                  内置 APP + TF 卡 /FangCun/apps/
6. 进入桌面                  若上次锁屏前的 APP 声明了“唤醒后恢复”，直接回到该 APP
```

触摸未就绪时官方固件直接停在开机图。FangCunOS 改为显示错误页并保留电源键关机能力。

---

## 6. 驱动层

### 6.1 L0：官方驱动（原样）

| 组件 | 用途 | 备注 |
| :--- | :--- | :--- |
| `read_pico` | 板级初始化、I2C、IO 扩展、屏电源轨、EPD 扫描时序、TF 卡、蜂鸣器、Flash HPM | 必须 `WHOLE_ARCHIVE` 链接（HPM 表靠它覆盖） |
| `read_pico_pmu` | PMU 协议 | 只由 `power` 线程调用 |
| `epdiy` | 墨水屏渲染 | LGPL-3.0-or-later，分发固件时需遵守（见 14 章 R6） |
| `e0470_epaper_waveform` | 波形表 | 数据表，禁止改 |
| `continuous_du` | 连续 DU | 按需分配 |
| `cst836u`、`sc7a20h`、`fca9555`、`sy7636a` | 芯片驱动 | `sy7636a`、`fca9555` 的写接口被 G2 包裹 |
| `pwm_audio` | PWM 音频 | 蜂鸣器底层 |
| `read_pico_transfer` | Wi-Fi 上传 | 第一阶段不引入，第 12 章再用 |

工具链固定 **ESP-IDF v6.1**（官方硬性要求；`read_pico_flash_hpm.c` 依赖 v6 的头文件，`latest` 镜像会编不过）。

### 6.2 L1：HAL 接口

HAL 的职责是三件事：把官方驱动包成与具体芯片无关的接口；把官方 `main/` 里调好的策略固化下来；保证并发安全。HAL 不向上暴露任何 epdiy 或芯片驱动的类型。

| 模块 | 主要接口（示意） | 封装的官方代码 | 固化的策略 |
| :--- | :--- | :--- | :--- |
| `hal_display` | `present(rect, mode)` · `present_from_white()` · `clear()` · `rails_off()` · 画点与填充 · `ink_begin / ink_end`（后期） | epdiy、波形、`read_pico_epd_timing`、官方 `display.c` | 模式只有 `FAST(DU)`、`PAGE(GL16)`、`FULL(GC16)`、`INK`；每 14 次软刷自动升一次 GC16；轨空闲 8 秒下电（由 HAL 自己的任务负责，上层不用定时调用）；欠载自动降到 12 MHz 并重刷；`VCOM_EN` 门控不动 |
| `hal_touch` | `read(points)` · `sleep()` · `wake()` · `irq_wait(timeout)` | `cst836u`、`read_pico_touch_reset` | 深睡后只能复位唤醒；三键区坐标换算（`y ≥ 1300`，中心 `x = 80 / 240 / 400`） |
| `hal_power` | `status()` · `next_event()` · `report_ready()` · `soft_sleep()` · `power_off()` · `restart()` | `read_pico_pmu` | 命令白名单；两阶段动作；`KEY_FORCE_OFF` 协作关机 |
| `hal_storage` | `card_present()` · `mount()` · `unmount()` · `info()` | `read_pico_sd` | 拔卡即失效，重新插入需显式重挂；格式化不对上层开放 |
| `hal_imu` | `power(on)` · `read(xyz)` · `arm_pickup()` | `sc7a20h`、坐标变换 | 不用即掉电；设备坐标系 |
| `hal_buzzer` | `tone(hz, ms)` · `stop()` | `read_pico_buzzer` | 停止时必须关 PWM 并拉低 `GPIO2` |
| `hal_led` | `set(color, brightness)` · `release()` | PMU `LED_SET` | 充电指示优先 |
| `hal_rtc` | `get()` · `set()` · `alarm_set()` | PMU `TIME_*`、`ALARM_*` | PMU 时钟精度约 ±1–2%，需要校时 |
| `hal_board` | `lock() / unlock()` · `info()` · `sleep_prepare(host_off)` · `sleep_resume()` | `read_pico_board`、官方 `sleep.c` | 睡前收口顺序原样保留：停蜂鸣器 → IO 扩展器收口 → 加速度计掉电 → 触摸深睡 |

### 6.3 并发规则

1. **板级锁**：一把递归互斥锁 `hal_board_lock`。凡是会改 IO 扩展器输出的操作都必须持锁：屏上电、下电、刷新全过程，触摸复位与唤醒，睡眠收口与恢复。这直接解决 2.3 第 3 条的竞争。刷新一次最长约 430 ms，期间触摸复位排队等待，可以接受。
2. **单一所有者**：PMU 驱动只在 `power` 线程调用；epdiy 高层状态和字形缓存只在 `gui` 线程调用；SD 的挂载与卸载只在 `storage` 线程调用。
3. **I2C 总线**：ESP-IDF 的 `i2c_master` 驱动自带总线锁，多线程访问不同器件是安全的；需要保证的只是上面两条里“驱动自身的静态状态”。
4. **刷新期间降低 PSRAM 压力**：`gui` 在调用 `present` 前发“即将刷新”通知，文件批量读写、图片解码这类系统内部任务让路；APP 侧的刷新接口默认是同步的，APP 线程自然处于等待状态。

---

## 7. 内核与系统服务

### 7.1 内核原语 `fc_core`

对 FreeRTOS 的薄封装，目的是给服务和 APP 一套稳定的接口，APP 永远不直接碰 FreeRTOS。

| 原语 | 作用 |
| :--- | :--- |
| `fc_thread` | 线程创建、退出、join；记录所属 APP |
| `fc_mutex` / `fc_semaphore` | 互斥与信号量 |
| `fc_mq` | 定长消息队列，服务与 APP 之间的主要通信方式 |
| `fc_pubsub` | 发布订阅，用于输入事件、电源事件、卡插拔事件的广播 |
| `fc_record` | 服务注册表：服务启动时 `create("gui", ptr)`，使用者 `open("gui")` |
| `fc_timer` | 软件定时器，回调在定时器线程执行 |
| `fc_log` | 分级日志，带标签，输出到 USB 串口 |
| `fc_check` | 断言；失败时记录位置后重启 |
| `fc_app_heap` | APP 区分配器 |

### 7.2 系统服务

| 服务 | 职责 | 第一阶段范围 |
| :--- | :--- | :--- |
| `gui` | 视图栈管理、输入分发给最上层视图、状态栏、调用 `hal_display` 刷屏并决定波形 | 全屏视图 + 状态栏 + 模态对话框层 |
| `input` | 触摸去抖、手势识别（点按、长按、四向滑动）、三键的按下 / 短按 / 长按、全局键拦截 | 全部 |
| `power` | 电池与充电状态、电源键事件、锁屏、空闲 2 分钟自动锁屏、三种睡眠档位、低电量保护、强制关机协作 | 行为与官方一致 |
| `storage` | 卡挂载、插拔广播、带权限检查的文件接口、按 APP 记录打开的文件 | 全部 |
| `loader` | 启动与结束 APP（内置和外部）、资源回收、崩溃防护 | 全部 |
| `appmgr` | 扫描应用目录、解析清单、维护应用列表、安装、卸载 | 全部 |
| `notification` | 蜂鸣器提示音、指示灯 | 基础 |
| `settings` | 键值配置（NVS），睡眠档位、字体、语言、刷新偏好 | 基础 |
| `dialogs` | 确认框、消息框、列表选择 | 基础 |
| `transfer` | 接收 `.pap` 包放入 `inbox/` | **后期** |

### 7.3 资源归属

每个服务在分配资源时记下“属于哪个 APP”（通过线程本地变量得到当前 APP）。APP 结束时 `loader` 依次通知各服务回收：`gui` 移除它的视图，`storage` 关闭它打开的文件，定时器、订阅、线程全部撤销，最后整块作废 APP 内存区。这样无论 APP 是正常退出还是被强制结束，都不会留下垃圾。

---

## 8. APP 框架

### 8.1 运行模型

- 一个 APP 是一个入口函数，运行在自己的线程里，内部是事件循环（与 Flipper 相同）。
- 内置 APP 和外部 APP 用同一套 `fc_api`，区别只是内置的编进固件、外部的从 TF 卡加载。
- 同一时刻只有一个前台 APP；桌面本身也是一个内置 APP。

```c
// 用户 APP 的最小形态（示意）
#include <fc_api.h>

static void draw(FcCanvas* canvas, void* ctx) {
    fc_canvas_clear(canvas);
    fc_canvas_text(canvas, 40, 100, FcFontTitle, "你好，小纸 Pico");
}

static void input(const FcInputEvent* ev, void* ctx) {
    fc_mq_put((FcMq*)ctx, ev, 0);            // 输入回调里只转发，不做重活
}

int app_main(int argc, char* argv[]) {
    FcMq* q = fc_mq_alloc(8, sizeof(FcInputEvent));
    FcViewPort* vp = fc_view_port_alloc();
    fc_view_port_set_draw(vp, draw, NULL);
    fc_view_port_set_input(vp, input, q);
    fc_gui_add(vp, FcLayerFullscreen);

    FcInputEvent ev;
    while (fc_mq_get(q, &ev, FC_FOREVER) == FcOk) {
        if (ev.kind == FcInputKey && ev.key == FcKeyBack && ev.type == FcShort) break;
        fc_view_port_update(vp, FcRefreshAuto);     // 请求重画，由系统决定波形
    }

    fc_gui_remove(vp);
    fc_view_port_free(vp);
    fc_mq_free(q);
    return 0;
}
```

### 8.2 界面模型

- **画布**：APP 拿到的是逻辑坐标 684 × 1216、16 级灰度的画布，提供点、线、矩形、圆角矩形、文字、灰度位图等原语。旋转、物理帧缓冲、字形缓存都在系统内部。
- **绘制回调在 `gui` 线程执行**：字体缓存和帧缓冲因此始终单线程访问，不需要加锁。APP 自己的数据如果被绘制回调和主线程同时访问，需要用 `fc_mutex` 保护（与 Flipper 的约定一致）。
- **刷新提示**：APP 不接触波形，只给提示。

| 提示 | 系统行为 | 典型用途 |
| :--- | :--- | :--- |
| `FcRefreshAuto` | 系统根据变化面积和内容自行选择 | 默认 |
| `FcRefreshFast` | 局部 DU，快但只有黑白、有残影 | 光标、按下反馈、数字跳动 |
| `FcRefreshPage` | 整页 GL16 | 翻页、列表滚动 |
| `FcRefreshFull` | 整屏 GC16，清残影 | 进入新画面、显示灰度图 |

  每 14 次软刷自动插入一次 GC16、灰度图离开前先刷白，这些策略由系统统一执行。
- **第二阶段的高层控件**：列表、菜单、对话框、文本阅读视图、软键盘。第一阶段只做视图口和画布，内置 APP 用到什么控件就沉淀什么。

### 8.3 输入与全局键

输入事件统一为一种结构：类型（触摸 / 手势 / 按键）、动作（按下、抬起、移动、短按、长按、点按、四向滑动）、坐标、键值。

三个屏下按键的系统约定（用户 2026-12-15 修订，取代 2026-12-14 的版本）：

| 键 | 短按 | 长按 |
| :--- | :--- | :--- |
| `KEY1`（左） | **返回上一步**：桌面里回上一层；应用收到 `FcEventBack`，自己回上一层，最外层就退出（M2.3） | 交给 APP |
| `KEY2`（中） | 退出当前 APP、直接回桌面主页（系统拦截，APP 拦不住） | 同短按 |
| `KEY3`（右） | 交给 APP（系统不赋予含义） | 交给 APP |
| 电源键 | 锁屏 | 由 PMU 处理（8 秒协作关机，10 秒强制断电） |

左右键完全归 APP，所以原来的 `keys.raw` 权限取消。中键是唯一的退出键，任何 APP 都拦不住它。APP 收到退出请求后 3 秒内没有返回，系统**重启整机**回到桌面，而不是强杀线程（强杀可能留下被占住的系统锁，见 R5）；重启前同步 TF 卡，开机后提示“某某未响应”。

### 8.4 生命周期

| 时机 | 系统行为 | APP 该做的 |
| :--- | :--- | :--- |
| 启动 | 加载、创建线程、调入口，可带参数 | 读取上次保存的状态 |
| 锁屏（浅睡档） | 发 `Suspend` 事件 → 睡眠 → 唤醒后发 `Resume` | 暂停计时、保存关键状态 |
| 锁屏（软睡 / 关机档，主机断电） | 发 `Exit` 请求，限时 3 秒 | **必须把状态存盘**，下次冷启动恢复 |
| 用户退出 | 发 `Exit` 请求，限时 3 秒 | 从入口函数返回 |
| 超时未退出 | 强制结束线程并回收全部资源 | — |
| TF 卡被拔出 | 外部 APP 立即强制结束（它的代码和数据都在卡上） | — |

### 8.5 接口与版本（ABI）

照搬 Flipper 的办法：

- `fc_api/api_symbols.csv` 是开放给 APP 的全部符号，每行一个，带 `+`（开放）或 `-`（不开放）标记，文件头有 API 版本 `主.次`。
- 工具根据它生成固件里的符号表和 SDK 头文件包。CI 检查：头文件里新增了函数但 csv 里没登记，构建失败。
- 版本规则：删除函数或改签名 → 主版本 +1；新增函数 → 次版本 +1。
- 加载条件：`APP 主版本 == 固件主版本` 且 `APP 次版本 <= 固件次版本`。不满足时在列表里显示“需要升级系统”或“应用过旧”，不允许启动。
- 兜底：即使版本号写错，重定位时缺符号也会失败并报出缺的是哪个符号。

接口设计纪律（保证 ABI 稳定）：
- 只用不透明句柄和基本 C 类型，不暴露结构体布局；
- 不暴露 epdiy、芯片驱动、FreeRTOS、ESP-IDF 的任何类型；
- 枚举只追加不重排；
- 第一版接口宁少勿多，加容易、删要升主版本。

开放给 APP 的符号范围：`pos_*` 接口；精选的 C 标准库（字符串、格式化、数学、`malloc` 系列映射到 APP 区）；编译器运行时辅助函数。**不开放**：文件系统的原始 `fopen`（改走 `fc_file_*`，带路径权限）、任何驱动与外设接口、NVS、Flash、网络原始接口。

### 8.6 权限

清单里声明，接口层检查，列表详情页展示给用户。

| 权限 | 开放的能力 |
| :--- | :--- |
| （默认） | 界面、输入、定时器、自己的数据目录 `data:`、自己包里的只读资源 `assets:` |
| `storage.shared` | TF 卡上的共享目录（`books/`、`pictures/` 等） |
| `storage.full` | 整张 TF 卡（文件管理器类） |
| `buzzer` | 蜂鸣器 |
| `led` | 指示灯 |
| `imu` | 加速度计 |
| `ink` | 手写模式（连续 DU，占用 0.83 MB） |
| `keep_awake` | 停留期间不自动锁屏 |
| `net`（后期） | 网络 |

路径一律写成前缀形式（`data:save.bin`、`assets:logo.g4`），禁止 `..`、反斜杠和空段，由 `storage` 服务换算成真实路径。`/FangCun/system/` 对所有 APP 不可见。

---

## 9. 用户 APP：从 TF 卡到运行

### 9.1 包与清单

安装后的形态是一个目录，分发时的形态是一个文件：

| 形态 | 样子 | 用途 |
| :--- | :--- | :--- |
| 安装形态 | `/FangCun/apps/<appid>/` 目录 | 系统运行时读它；开发调试时也可以直接把目录拷进去 |
| 分发形态 | `<appid>-<version>.pap`，标准 ZIP | 单文件，便于拷贝和以后的手机传输；放进 `inbox/` 自动安装 |

目录内容：

```
<appid>/
├── manifest.json     清单（必须）
├── app.elf           程序（必须）
├── icon.g4           图标，96×96、4bpp 灰度裸数据，4608 字节（可选）
└── assets/           只读资源（可选）
```

清单：

```json
{
  "manifest": 1,
  "id": "com.example.hello",
  "name": { "zh": "你好", "en": "Hello" },
  "version": "1.0.0",
  "author": "someone",
  "description": "一句话说明",
  "target": "read_pico",
  "api": "1.0",
  "entry": "app.elf",
  "elf_size": 23456,
  "elf_crc32": "89ABCDEF",
  "icon": "icon.g4",
  "stack_kb": 8,
  "heap_kb": 512,
  "permissions": ["storage.shared", "buzzer"],
  "flags": ["resume_after_wake"]
}
```

| 字段 | 规则 |
| :--- | :--- |
| `id` | 3–64 字符，小写字母、数字、`. _ -`；同时是目录名；发布后不能改 |
| `target` | 必须是 `read_pico`，否则不列出 |
| `api` | 由 SDK 打包时自动写入 |
| `elf_size` / `elf_crc32` | 由打包工具计算，启动前校验，防止拷贝不完整 |
| `stack_kb` / `heap_kb` | 缺省 8 / 512；超过系统上限则拒绝 |
| `flags` | `resume_after_wake`（解锁后直接回到本 APP）、`fullscreen`（隐藏状态栏） |

图标用裸灰度数据而不是 PNG，是为了列表显示时不解码、一次读取即可上屏；转换由 SDK 工具完成。清单解析用 `espressif/cjson`（官方固件的依赖锁文件里已经有它）。

### 9.2 TF 卡目录

```
TF 卡根目录/
└── FangCunOS/
    ├── apps/                  已安装的 APP，每个一个目录
    │   └── <appid>/
    ├── apps_data/             APP 的私有数据，与程序分开，升级和重装不丢
    │   └── <appid>/
    ├── inbox/                 待安装的 .pap（装完删除；失败的改名为 .failed）
    ├── .staging/              安装中的临时目录
    ├── .trash/                已卸载待清理
    ├── system/                系统配置、崩溃记录、应用状态（APP 不可见）
    └── fonts/                 系统字体
```

系统字体查找顺序：`/FangCun/fonts/` → `/fonts/` → `/assets/fonts/`（后两个是官方固件的位置，保持兼容）。

### 9.3 扫描与列表

触发时机：开机、TF 卡插入、进入“应用管理”、安装或卸载完成之后。

流程：遍历 `apps/` 的一级子目录 → 读 `manifest.json` → 校验字段 → 生成应用记录（名称、版本、图标路径、状态）。不合格的目录不会被忽略，而是带原因列出来（“清单损坏”“不是本机型”“需要升级系统”“应用过旧”），方便用户知道为什么打不开并删除它。

桌面显示内置 APP 加上所有状态正常的外部 APP。无卡时只显示内置 APP。

两个实际问题的处理：
- **名称缺字**：内置字体只覆盖界面用字。有 TF 卡字体时用完整字库显示；没有时，名称里出现缺字就退回显示英文名，再没有就显示 `id`。
- **扫描速度**：TF 卡上逐个打开小文件较慢。第一阶段直接全量扫描并实测；如果 50 个应用超过 1 秒，再加索引缓存 `system/apps.idx`（以目录项的名称、修改时间为键）。

### 9.4 加载与运行

```
用户点击图标
  │
  ├─ 1. 启动前检查   版本兼容 · 卡在位 · 未被崩溃防护停用 · elf 大小与 CRC 正确 · APP 区够用
  │                   首次运行第三方 APP：弹确认框，展示它声明的权限
  ├─ 2. 准备环境     清空 APP 区 · 建立 APP 上下文 · 写入“正在运行 <appid>”崩溃标记
  ├─ 3. 加载         esp_elf_init → esp_elf_relocate_source（从文件流式读取、重定位、解析符号）
  │                   失败则提示原因（如“缺少符号 fc_xxx”），回到桌面
  ├─ 4. 运行         在 1 核创建 APP 线程 → esp_elf_request 调入口 app_main
  ├─ 5. 退出         入口返回 → esp_elf_finalize → 各服务回收该 APP 的资源
  │                   → esp_elf_deinit → APP 区整块作废 → 清除崩溃标记
  └─ 6. 回到桌面     整屏刷新一次
```

内置 APP 走同样的 2、4、5、6 步，只是没有加载。

### 9.5 安装

来源只有一个入口：`inbox/` 里出现 `.pap` 文件。开机、插卡、进入应用管理时检查。

```
1. 校验 ZIP 结构，限制解压后总大小和文件数
2. 解压到 .staging/<appid>-<version>/          （文件名不合法、含 .. 的条目直接判失败）
3. 校验 manifest 与 elf（同 9.3、9.4 的检查）
4. 若已安装同 id：旧目录改名移入 .trash/       （apps_data/<appid>/ 不动）
5. .staging/<...> 改名为 apps/<appid>/           ← 这一步是原子的
6. 删除 inbox 里的包；刷新列表
失败：清掉 .staging 下的残留，把包改名为 <name>.pap.failed，原因写入 system/install.log
```

断电安全：任何一步断电，下次开机清理 `.staging/` 和 `.trash/` 即可，`apps/` 里只会有完整的旧版本或完整的新版本。

ZIP 解压可以复用官方 `main/book/zip_reader.c`（EPUB 用的那套），移植进 `fc_services`。

### 9.6 卸载

入口：应用管理 → 选中应用 → 删除。

```
1. 确认框：“删除《名称》？”，附带勾选项“同时删除应用数据”
2. apps/<appid>/ 改名移入 .trash/<appid>-<时间戳>/        ← 原子，瞬间完成，列表立即更新
3. 若勾选：apps_data/<appid>/ 同样移入 .trash/
4. 空闲时递归删除 .trash/ 下的内容；没删完就断电的，下次开机继续
5. 清除该应用的崩溃计数和信任记录
```

规则：正在运行的 APP 不能卸载（应用管理是前台时，其它 APP 必然没在运行，这条天然成立）；内置 APP 不能卸载；共享目录里的文件不随 APP 删除。

### 9.7 崩溃防护

原生 APP 访问非法地址会让整机重启，这是原生方案的固有代价（Flipper 也一样）。对策是让系统在重启后知道“是谁干的”：

- 启动 APP 前，在“重启不清除”的内存区写入标记（APP id + 魔数）；正常退出时清除。
- 开机时若发现标记还在且复位原因是异常，判定该 APP 崩溃：写入 `system/crash.log`，崩溃计数 +1，回到桌面并提示。
- 同一 APP 连续崩溃 2 次：标为“已停用”，再次运行需要用户确认。
- APP 无响应：`KEY2` 由系统输入线程处理，不依赖 APP 配合。APP 3 秒内没有退出，系统同步 TF 卡后重启整机回到桌面，并提示“未响应”（不强杀线程，见 8.3、R5）。

---

## 10. APP 运行时选型

| 维度 | 原生 ELF（推荐） | JavaScript（QuickJS） | WebAssembly（WAMR） |
| :--- | :--- | :--- | :--- |
| 与 Flipper 路线一致 | 是，同为“ELF + 符号表” | 否 | 否 |
| 运行速度 | 原生速度 | 解释执行，慢一到两个数量级 | 解释执行慢；AOT 较快但工具链复杂 |
| 固件体积代价 | 很小（加载器本身） | 约 0.65 MB（TreaderOS 实测） | 【未核对】 |
| APP 开发门槛 | 需要 ESP-IDF 交叉编译，用 C / C++ | 低，不用编译 | 中，多语言 |
| 画面自由度 | 高，可逐像素绘制 | 取决于系统提供的控件 | 高 |
| 隔离性 | **无**，APP 崩溃会重启整机，恶意 APP 无法防 | 好，出错只结束 APP | 好 |
| 现成组件 | `espressif/elf_loader`，官方维护，支持 S3 + PSRAM | QuickJS-ng | WAMR |
| 同硬件上的先例 | Tactility（其它 ESP32 板） | TreaderOS（本板） | 无 |

**结论：第一阶段选原生 ELF。** 理由：它就是你点名参考的 Flipper 的做法；性能和自由度最好，对墨水屏这种“每次刷新都很贵”的设备尤其重要；加载器是现成的官方组件，工作量集中在接口设计上。

它的短板是隔离性。为此架构上做了两件事：`loader` 把“怎么加载一个 APP”抽象成后端接口，清单里的 `entry` 后缀决定用哪个后端，以后要加 `.js` 或 `.wasm` 后端不用动其它服务；`fc_api` 是纯 C 接口，可以直接绑定给脚本运行时。也就是说，以后若要开放给不受信任的第三方应用，可以增加一个沙箱后端，而不是推倒重来。

---

## 11. SDK 与 APP 开发流程

面向写 APP 的人，目标是“不需要 FangCunOS 源码也能开发”。

```
sdk/
├── include/            fc_api 头文件（由 api_symbols.csv 生成，带版本号）
├── cmake/              fc_app.cmake：封装 elf_loader 的 project_elf()，固定编译参数
├── tools/
│   ├── fc_pack.py      校验清单、计算 CRC、转换图标、打成 .pap
│   └── fc_check.py     检查 ELF 引用的符号是否都在 api_symbols.csv 里（在电脑上就能发现缺符号）
└── examples/           hello、输入演示、文件读写、蜂鸣器
```

开发步骤：写 `app.json`（清单源）和源码 → `idf.py build` 得到 `app.elf` → `fc_pack.py` 生成 `.pap` → 拷到 TF 卡 `FangCun/inbox/` → 插卡开机自动安装。

崩溃排查：打包时保留带调试信息的 `.debug` 文件；设备崩溃日志里有 APP 的加载基址和崩溃地址，用 `elf_loader` 自带的 `elf_addr2line.py` 在电脑上还原到源码行。

---

## 12. 后期：手机传输

设计上已经为它留了两个接口，第一阶段不实现：

1. **`inbox/` 流水线**：传输层的全部职责就是“把一个 `.pap` 文件完整地写进 `inbox/`”（先写 `.part` 再改名）。校验、安装、回滚都在 `appmgr` 里，传输方式换了也不受影响。
2. **`transfer` 服务**：统一的会话接口（开始、进度、完成、取消），下面挂不同的通道。

| 通道 | 实现思路 | 评价 |
| :--- | :--- | :--- |
| Wi-Fi 热点 + 网页上传 | 复用官方组件 `read_pico_transfer`（已有热点、二维码配网、上传页面、存储策略注入），加一种 `.pap` 文件类型 | 工作量最小，手机不用装 APP，建议先做 |
| 蓝牙 BLE | 自定义 GATT 文件传输协议 + 手机端 APP（Flipper 是基于蓝牙串口的 RPC） | 体验最好，但要开发手机 APP，速度慢，适合小包 |
| USB | 板上 USB 是固定功能的串口 / JTAG 控制器，改成 U 盘模式要切换到 USB-OTG，会失去免按键烧录 | 不建议 |

传输期间按官方的做法处理两件事：暂停读取 TF 卡字体（避免与写入并发）、提高墨水屏扫描预填余量。

---

## 13. 开发计划

工期按一名熟悉 ESP-IDF 的开发者估算，是粗略值，M0 的预研结果出来后需要修订。

| 里程碑 | 内容 | 验收标准 | 估时 |
| :--- | :--- | :--- | :-: |
| **M0 基线与预研**（已完成，2026-12-14，[验收记录](M0_验收记录.md)；TF 卡加载 ELF 一项已在 M1 真机补验通过） | 建 `fangcunos/` 工程；拷入官方驱动并生成锁文件；安全闸门 G2、G5；最小固件能点亮屏幕。两个预研实验：① `elf_loader` 在 IDF v6.1 上编译并从 TF 卡加载一个 hello ELF 到 PSRAM 运行；② APP 在 PSRAM 中做计算的同时整屏刷新，统计欠载次数 | 真机串口看到开机日志与“VCOM loaded from PMU”；被包裹的危险函数返回拒绝；两个实验有明确结论和数据 | 1.5 周 |
| **M1 HAL 与内核**（代码验收与真机自动阶段已通过，2026-12-15，[验收记录](M1_验收记录.md)；浅睡、软关机两项待复测） | `fc_hal` 全部模块、板级锁；`fc_core` 原语；主机侧单元测试框架 | 用 HAL 写的测试程序覆盖：三种刷新模式、触摸与三键、电池读数、TF 卡挂载与拔插、锁屏三档位。并发压力测试（刷新时反复复位触摸）下 IO 扩展器输出无异常 | 2.5 周 |
| **M2 开机画面、桌面与 TF 卡应用启动**（纵向切片，[实施规格](M2_实施规格.md)、[M2.1 补充](M2_1_实施规格.md)；真机验收通过，2026-12-15，[验收记录](M2_验收记录.md)） | 画布与文字库 `fc_ui`、界面字体；服务的最小集合：屏幕归属、输入、浅睡锁屏、应用扫描、加载器、事件日志；应用接口 0.1 与符号白名单；开机画面与桌面；SDK、两个示例和三个测试应用 | 开机只有一次整刷加 4 次小方块快刷；桌面菜单列出卡上应用并能启动；左右键交给 APP，中键回桌面；缺接口、不退出、崩溃三种情况各有明确提示；反复启动退出 20 次内存不降 | 2.5 周 |
| **M3 服务补全** | 设置、通知、对话框服务；软睡与关机锁屏档、低电量保护、空闲自动关机；电源与睡眠行为与官方一致 | 锁屏三档、2 分钟自动锁屏、轨空闲下电、每 14 次自动 GC16 的行为与官方固件一致 | 2 周 |
| **M4 外部 APP 完善** | APP 的文件接口与权限；崩溃防护的停用策略；`api_symbols.csv` 到 SDK 头文件包的生成；内置 APP（设置、硬件检测）；锁屏后恢复到上次的 APP | 权限越界被拒绝；连续崩溃 2 次的 APP 被停用；关机档锁屏后冷启动能回到上次的 APP | 2.5 周 |
| **M5 应用管理** | 应用管理界面；`.pap` 打包工具；`inbox` 安装；卸载；断电恢复 | 在设备上完成“拷入包 → 自动安装 → 运行 → 删除（含 / 不含数据）”全流程；在安装和卸载的每一步人为断电，重启后状态一致；运行中拔卡不死机 | 2.5 周 |
| **M6 稳定与发布** | 长时间压力测试、功耗测量、开发者文档、3–5 个示例 APP、第一版发布包 | 连续运行 24 小时无重启；待机与关机电流与官方固件同量级；按文档可从零写出并装上一个 APP | 2 周 |
| **后期** | Wi-Fi 传输、包签名、高层控件库、在线升级分区、脚本运行时后端 | 另行立项 | — |

合计约 18 周（M2 起按 2026-12-15 的调整重排，总量基本不变）。M0 的两个实验若有一个不通过，M4 的方案需要调整（见下一章），其余里程碑不受影响。

验证等级沿用官方仓库的约定，每次提交如实标注：`未编译` / `已编译` / `已烧写未验证启动` / `真机已验证`。墨水屏断电后保留画面，“屏幕上有内容”不能作为设备在运行的证据，必须看串口日志。

---

## 14. 风险与待验证项

| # | 风险 | 影响 | 应对 |
| :-: | :--- | :--- | :--- |
| R1 | `elf_loader` 2.1.0 在 **IDF v6.1** 上的兼容性 | 编不过或运行异常 | **已在真机验证（2026-12-14）**：能编译，内嵌 ELF 加载到 PSRAM 并运行成功。唯一的不兼容点是组件漏声明对 lwip 的依赖，在 `main/CMakeLists.txt` 里补链接即可，代价约 67 KB Flash。**TF 卡流式加载尚未验证**（测试卡没有 FAT 文件系统） |
| R2 | APP 代码在 PSRAM 中执行，刷新时与 epdiy 争抢 PSRAM 带宽 | 刷新出横条、降频 | **已在真机验证（2026-12-14）**：四种工况共 36 次刷新，欠载 0 次，像素钟保持 18 MHz。APP 持续大块拷贝 PSRAM 时，刷新耗时增加约 7%，但系统往帧缓冲画图的速度降到约五分之一。结论：不需要在刷新期间挂起 APP；画图变慢留到 M2 评估（见验收记录第 4 节） |
| R3 | 原生 APP 无隔离，一个 APP 的越界写可能破坏系统 | 重启、数据损坏 | 崩溃防护（9.7）；文件一律先写临时文件再改名；首次运行确认；后期提供沙箱后端 |
| R4 | 关闭 `elf_loader` 内置的 libc / IDF 符号表后，APP 需要的编译器运行时函数（64 位除法、浮点转换等）可能缺失【待验证】 | APP 加载失败 | M0 实验①时用 `fc_check.py` 统计缺失符号，补进白名单 |
| R5 | 强制结束一个持有系统锁的 APP 线程会造成死锁 | 系统卡死 | 服务接口不在持锁状态下回调 APP 代码；绘制回调设超时；仍然卡死则由看门狗重启并计入崩溃 |
| R6 | epdiy 是 LGPL-3.0，静态链接进固件后对外分发有合规要求 | 法律风险 | 分发时公开 epdiy 这部分源码并提供可重新链接的目标文件，或整体开源。请在对外发布前确认开源策略 |
| R7 | 字形缓存、APP 区、Wi-Fi 同时使用时 PSRAM 不够 | 打不开 APP | APP 区固定预留；Wi-Fi 只在传输时开启；M2 结束时实测并修订 5.4 的表 |
| R8 | 官方驱动后续更新（PMU 固件文档是 1.0.8 / 1.0.9，**实测本机 PMU 固件是 1.1.0**，比手头文档新） | 行为差异 | `vendor/` 加锁文件；升级走“重新拷贝 + 回归测试”流程 |
| R9 | 内置字体缺字导致 APP 名称、界面显示方块 | 体验差 | 9.3 的兜底；发布包附带 TF 卡字体；评估在 4 MB 应用分区里内置更大的字符子集 |

---

## 15. 需要你确认的决策

以下各项我都给了建议值，不回复就按建议值推进。

| # | 决策 | 建议 | 影响范围 |
| :-: | :--- | :--- | :--- |
| 1 | 用户 APP 的运行时 | 原生 ELF（第 10 章）。**已确认（2026-12-14）**：走 Flipper 路线 | 决定 M4 的全部设计 |
| 2 | 系统名称、TF 卡目录名、包后缀 | `FangCunOS`、`/FangCun`、`.pap`。**已定名（2026-12-20）**：原暂定 `PicoOS`、`/PicoOS` | 全局命名 |
| 3 | 三个按键的系统约定 | 8.3 的表（左 = 返回，中 = 桌面，右 = APP 自定义）。**已确认（2026-12-14）** | 交互习惯，与官方演示固件不同 |
| 4 | 官方驱动的引入方式 | 原样拷贝进 `fangcunos/components/vendor/` 并加锁文件 | 工程结构 |
| 5 | VCOM 读取失败时的行为 | 只读、用默认值、显示警告、不提供标定页（4.3） | 硬件安全 |
| 6 | 官方演示页是否移植 | 只移植对日常有用的几项，合并成一个“硬件检测”内置 APP | M3 工作量 |
| 7 | 第三方 APP 的信任策略 | 第一阶段：首次运行弹确认；签名放到后期 | 安全模型 |
| 8 | 是否对外开源 / 分发 | **暂缓决定**。不影响架构和 M0–M5 的开发；开发期间按下面三条保持两种选择都可行 | 合规 |

第 8 项暂缓期间的约定（保证以后无论开源还是闭源分发都来得及）：

1. `vendor/epdiy/` 保持官方 fork 原样，不在里面加自己的代码；需要改行为就在 HAL 里包一层。
2. 不开启安全启动和 Flash 加密，保留用户通过 USB 重新烧录固件的能力。
3. 维护一份第三方许可清单（epdiy：LGPL-3.0-or-later；官方固件与驱动：Apache-2.0；字体：OFL-1.1；`elf_loader`：Apache-2.0），发布包里附带许可文本。

---

## 附录：资料来源

本地（已直接阅读）：
- `firmware/AGENTS.md`、`firmware/docs/ONBOARDING.md`
- `firmware/main/`：`app_main.c`、`app/app.h`、`app/app_loop.c`、`app/app_registry.c`、`display.c`、`sleep.c`、`settings.h`
- `firmware/components/read_pico/`：`read_pico_board.c`、`read_pico_init.c`、`read_pico_flash_hpm.c` 及全部公开头文件
- `firmware/components/read_pico_pmu/`：`read_pico_pmu.h`、`read_pico_pmu_protocol.h`、`docs/llms-full_zh_cn.md`
- `firmware/components/`：`epdiy`（`highlevel.c`、`render.c`）、`continuous_du`、`e0470_epaper_waveform`、`cst836u`、`fca9555`、`sy7636a`、`read_pico_transfer` 的头文件
- `firmware/partitions_16M.csv`、`sdkconfig.defaults`
- `docs/02_official_mirror/read_0/start/treaderos.mdx`

网络（2026-12-14 获取）：
- Espressif elf_loader：<https://github.com/espressif/esp-iot-solution/tree/master/components/elf_loader>（README、Kconfig、`idf_component.yml`、CHANGELOG、`elf_loader.cmake`、`include/esp_elf.h`、`src/esp_elf_adapter.c`）
- Flipper Zero：<https://github.com/flipperdevices/flipperzero-firmware>（`documentation/AppsOnSDCard.md`、`documentation/AppManifests.md`、`lib/flipper_application/application_manifest.h`、`applications/services/` 目录）
- TreaderOS：<https://github.com/bidabrain/treaderos>（`README.md`、`docs/DESIGN.md`、`docs/APP_GUIDE.md`）
- Tactility：<https://github.com/TactilityProject/Tactility>（`README.md`、`Documentation/ideas.md`）

未核对、仅凭通用知识写入的内容：Flipper `furi` 原语与视图口模型的细节、WAMR 的体积与性能数据、BLE 传输速度。这些不影响本方案的主线决策。
