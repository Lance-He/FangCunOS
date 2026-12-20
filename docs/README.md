# 小纸 Pico 项目文档总索引

> 目录规整日期：2026-12-14。本目录只放文档；官方源码仓库在工作区根目录原样留档，不在此处。

## 改名说明（2026-12-20）

- **新名字：** 自研系统 PicoOS 改名 **FangCunOS**（中文名“方寸”）；电脑端管理软件 PicoLink 改名 **FCLink**。
- **名字由来：** 《西游记》里菩提祖师传道的地方叫灵台方寸山。“灵台”和“方寸”都指本心，所以“方寸”既是一处修行的地方，也是心；用它来说这台方寸大小的设备，以及从这里连接外物。
- **跟着改的名字：**

  | 原来 | 现在 |
  | :--- | :--- |
  | 工程目录 `picoos/`、`picolink/` | `fangcunos/`、`fclink/` |
  | 固件工程名和产物 `picoos`、`picoos.bin` | `fangcunos`、`fangcunos.bin` |
  | 代码前缀 `pos_` / `POS_` / `Pos` | `fc_` / `FC_` / `Fc` |
  | 应用 ID `com.picoos.*` | `com.fangcun.*` |
  | TF 卡目录 `/PicoOS` | `/FangCun` |
  | NVS 命名空间 `picoos_cfg` / `picoos_net` / `picoos_apps` / `picoos_link` | `fangcun_cfg` / `fangcun_net` / `fangcun_apps` / `fangcun_link` |
  | 环境变量 `PICOOS_*`、编译开关 `CONFIG_PICOOS_*` | `FANGCUN_*`、`CONFIG_FANGCUN_*` |
  | 发现探测串 `PICOLINK?`、帧头 `PLF1`、内容类型 `application/x-picolink-frame` | `FCLINK?`、`FCF1`、`application/x-fclink-frame` |
  | 电脑端配置目录 `%APPDATA%\com.picoos.picolink`、SDK 的 `%APPDATA%\picoos-sdk` | `%APPDATA%\com.fangcun.fclink`、`%APPDATA%\fangcun-sdk` |
  | TF 卡默认卷标 `PICO` | `FANGCUN` |

- **没改的名字：** 硬件层一律不改，包括“小纸 Pico”“Read Pico”、`read_pico_*`、设备名 `Pico-XXXX`、`firmware/`、`dot_open_platform/`、`components/vendor/` 里的全部内容，以及 FCLink 里画设备外形的 `PicoBody`、`pico_shape.ts`。
- **版本：** 改名后的第一版是 FangCunOS 0.6.0、FCLink 0.4.0，版本号接着往上走，不归零。PicoOS 0.5.0 及以前、PicoLink 0.3.0 及以前，指的是改名前的同一套软件。
- **改名带来的变化：**
  - 应用接口版本从 0.4 升到 1.0。接口名全部从 `pos_` 变成 `fc_`，旧应用要用新 SDK 重新编译；没重编的旧应用会被判为版本不兼容，不能启动。
  - 设备端的 Wi-Fi 升级和 FCLink 都只接受工程名是 `fangcunos` 的固件，旧版只接受 `picoos`。所以从 PicoOS 升到 FangCunOS 的第一次只能用 USB 烧录。
  - 新固件开机时迁移 NVS：四个旧命名空间各有一个完成标记，记在单独的命名空间 `fangcun_mig` 里。没有标记时，只把新命名空间里还没有的键从旧命名空间复制过去，已有的不覆盖；全部成功才写标记，失败了下次开机重试，中途断电也安全。旧键不删，不擦除。
  - TF 卡迁移（开机、热插拔、关机失败后重新挂载时都会做）：没有 `/FangCun` 时，把 `/PicoOS` 整体改名为 `/FangCun`；两个都有时合并一层：旧根目录下的每一项，新根目录没有就搬过去，同名目录再往下看一层，没有的搬、有的保留，已存在的一律不覆盖。然后应用数据目录 `data/com.picoos.<x>` 在 `data/com.fangcun.<x>` 不存在时改名过去。旧的 `/PicoOS` 不删，可能留下空目录或冲突的项；每个目录最多处理 64 项，超出的跳过。不格式化。
  - FCLink 第一次启动时，把旧配置目录里的 `tokens.json` 复制到新目录，不用重新配对。
  - 旧 PicoLink 找不到新固件，新 FCLink 也找不到旧固件（探测串不同）。协议版本号 `proto` 仍是 1。
  - 界面：状态栏显示 FangCunOS，开机和关机画面的大标题是“方寸”。
- **以前的文档：** `03_design/` 里各里程碑的实施规格和验收记录写于改名之前，名字已经统一替换成新名字。读到其中的固件文件名、日志、版本号时，要知道当时的实际名字是旧名。

## 目录结构

| 目录 | 内容 | 性质 |
| :--- | :--- | :--- |
| [01_hardware/](01_hardware/小纸Pico_硬件详细资料.md) | 本地整理的硬件技术手册（芯片选型、引脚、I2C、PMU、时序、红线） | 自有文档，可修改 |
| [02_official_mirror/](02_official_mirror/read_0/index.mdx) | 官方在线文档镜像（`MindReset/dot_web_docs @ f9d0746`，同步于 2026-12-13） | 官方原文，只读留档 |
| [03_design/](03_design/FangCunOS_技术方案.md) | 自研 OS 的技术方案与开发计划 | 自有文档，随开发演进 |

## 01 硬件资料

- [小纸Pico_硬件详细资料.md](01_hardware/小纸Pico_硬件详细资料.md)：结合包装实拍、官方手册、底层驱动与真机验证整理的完整硬件手册。开发时最常查的是第 6 章（引脚与 I2C 总表）和第 8.2 节（硬件保护红线）。

## 02 官方文档镜像

来源：<https://dot.mindreset.tech/docs/read_0>

- 产品规格与合规声明：[index.mdx](02_official_mirror/read_0/index.mdx)
- 开始使用与按键 / Boot 模式指引：[start/index.mdx](02_official_mirror/read_0/start/index.mdx)
- 官方演示系统功能说明：[demo_firmware.mdx](02_official_mirror/read_0/demo_firmware.mdx)
- DIY 编译与刷写指南：[firmware.mdx](02_official_mirror/read_0/firmware.mdx)
- 第三方系统安装 FAQ：[faq/firmware_install.mdx](02_official_mirror/read_0/faq/firmware_install.mdx)
- 保外维修与服务价格：[repair_pricing.mdx](02_official_mirror/read_0/repair_pricing.mdx)
- 提交你的系统至官方收录：[submit.mdx](02_official_mirror/read_0/submit.mdx)
- MindReset 官方仓库总览：[repositories.mdx](02_official_mirror/repositories.mdx)
- 社区第三方系统文档（27 款）：[start/](02_official_mirror/read_0/start/meta.json)。其中与本项目思路最接近、值得对照的是 [TreaderOS](02_official_mirror/read_0/start/treaderos.mdx)（可安装卸载应用的开放应用系统）。

## 03 技术方案

- [FangCunOS_技术方案.md](03_design/FangCunOS_技术方案.md)：系统分层架构、驱动抽象层、APP 运行时与安装卸载机制、硬件安全闸门、开发计划。
- [M0_实施规格.md](03_design/M0_实施规格.md)：里程碑 M0 的实施规格，包括工程骨架、安全闸门、最小固件和两个预研实验的做法。
- [M0_验收记录.md](03_design/M0_验收记录.md)：M0 在真机上的验收结果、预研数据、闸门复核发现的绕过路径、未验证事项。
- [M1_实施规格.md](03_design/M1_实施规格.md)：里程碑 M1 的实施规格，包括闸门加固、驱动抽象层、内核原语、测试框架和 M1 测试固件。
- [M1_验收记录.md](03_design/M1_验收记录.md)：M1 的代码验收结果、验收中改动的地方、接受的偏差、待做的真机验证清单。
- [M2_实施规格.md](03_design/M2_实施规格.md)：里程碑 M2 的实施规格：开机画面、桌面、TF 卡应用的扫描与启动、按键约定、应用接口 0.1 与开发包。
- [M2_1_实施规格.md](03_design/M2_1_实施规格.md)：M2.1 补充：关机画面、应用图标规范与默认图标、少闪刷新（换页、锁屏、唤醒不再整刷）。
- [M2_2_实施规格.md](03_design/M2_2_实施规格.md)：M2.2：桌面改版（四张小卡片、右上角电量）、系统状态与存储卡详情页、Wi-Fi 选择网络与对时、手动设置时间。
- [M2_3_实施规格.md](03_design/M2_3_实施规格.md)：M2.3：三键的系统含义，左键返回上一步、中键回主页、右键归应用；应用接口升到 0.2（新增 FcEventBack）。
- [后续开发计划.md](03_design/后续开发计划.md)：2026-12-16 起的计划：M2.4 收尾，M3 拆成设置服务、通知与对话框、电源与睡眠三步，以及 M4–M6 的安排。
- [M3_实施规格.md](03_design/M3_实施规格.md)：M3：设置服务与设置界面、网络自动连接与自动对时、应用对话框（接口 0.3）、按档位锁屏、自动关机、低电量保护；三个会话的分工与文件归属。
- [M3_验收记录.md](03_design/M3_验收记录.md)：M3 的分工与交付、验收方的改动、构建级结果、审查、接受的偏差、待做的真机测试。
- [M4_FCLink_设计.md](03_design/M4_FCLink_设计.md)：电脑端管理软件 FCLink 和设备端联机服务的总体设计、分区迁移、分工、验收。
- [M4_FCLink_协议.md](03_design/M4_FCLink_协议.md)：FCLink 协议 v1（发现、配对、画面、输入、APP、日志、OTA）。
- [M4_验收记录.md](03_design/M4_验收记录.md)：M4 的分工与交付、过程中的变更、审查、构建和测试结果、接受的偏差、待做的真机验收。
- [M5_实施规格.md](03_design/M5_实施规格.md)：M5 外部应用完善的规格：文件接口与权限、崩溃防护、冷启动恢复、电脑端管理应用、SDK 工具、硬件检测示例。
- [M5_验收记录.md](03_design/M5_验收记录.md)：M5 的交付、变更、复核结果、接受的偏差、待做的真机测试。
- [版本号规则.md](03_design/版本号规则.md)：每次改动升版本号、每次烧录版本必须变大的规则，以及检查工具。
- [设置菜单整理.md](03_design/设置菜单整理.md)：设备设置菜单从 3 页合并成 5 个分组的规格和验收记录。
- [FCLink_UI_墨水屏风格.md](03_design/FCLink_UI_墨水屏风格.md)：FCLink 像素墨水屏界面和异形窗口的规范与验收记录。
- [M2_验收记录.md](03_design/M2_验收记录.md)：M2 的代码验收结果、验收中改动的地方、接受的偏差、待做的真机验证。

## 工作区内留档的官方源码（不在 docs/ 下，原样不动）

| 目录 | 来源仓库 | 本地 Commit | 说明 |
| :--- | :--- | :--- | :--- |
| [firmware/](../firmware/README.zh-CN.md) | `MindReset/read_pico_firmware` | `6a247cc` | 官方出厂演示固件、板级支持包（BSP）、芯片驱动、PMU 协议文档 |
| [dot_open_platform/](../dot_open_platform/devices/read_0/README.md) | `MindReset/dot_open_platform` | `64cf59e` | Dot 开放硬件资料，含小纸 Pico 外壳 STEP 模型 |

官方源码内的关键文档入口：

- 仓库规则与页面契约：[AGENTS.md](../firmware/AGENTS.md)
- 新开发者上手指南（环境、烧写、排障）：[ONBOARDING.md](../firmware/docs/ONBOARDING.md)
- 固件版本变更日志：[CHANGELOG.md](../firmware/docs/CHANGELOG.md)
- CW32L010 PMU 协议完整参考：[llms-full_zh_cn.md](../firmware/components/read_pico_pmu/docs/llms-full_zh_cn.md) / [数据手册 PDF](../firmware/components/read_pico_pmu/docs/read_pico_pmu_datasheet_v1.0.8_zh_cn.pdf)
- 外壳 3D 模型：[read_0-enclosure.step](../dot_open_platform/devices/read_0/enclosure/step/read_0-enclosure.step)（[说明](../dot_open_platform/devices/read_0/enclosure/README.md)）
