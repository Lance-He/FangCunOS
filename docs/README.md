# 小纸 Pico 项目文档总索引

> 目录规整日期：2026-12-14。本目录只放文档；官方源码仓库在工作区根目录原样留档，不在此处。

## 目录结构

| 目录 | 内容 | 性质 |
| :--- | :--- | :--- |
| [01_hardware/](01_hardware/小纸Pico_硬件详细资料.md) | 本地整理的硬件技术手册（芯片选型、引脚、I2C、PMU、时序、红线） | 自有文档，可修改 |
| [02_official_mirror/](02_official_mirror/read_0/index.mdx) | 官方在线文档镜像（`MindReset/dot_web_docs @ f9d0746`，同步于 2026-12-13） | 官方原文，只读留档 |
| [03_design/](03_design/PicoOS_技术方案.md) | 自研 OS 的技术方案与开发计划 | 自有文档，随开发演进 |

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

- [PicoOS_技术方案.md](03_design/PicoOS_技术方案.md)：系统分层架构、驱动抽象层、APP 运行时与安装卸载机制、硬件安全闸门、开发计划。
- [M0_实施规格.md](03_design/M0_实施规格.md)：里程碑 M0 的实施规格，包括工程骨架、安全闸门、最小固件和两个预研实验的做法。
- [M0_验收记录.md](03_design/M0_验收记录.md)：M0 在真机上的验收结果、预研数据、闸门复核发现的绕过路径、未验证事项。
- [M1_实施规格.md](03_design/M1_实施规格.md)：里程碑 M1 的实施规格，包括闸门加固、驱动抽象层、内核原语、测试框架和 M1 测试固件。
- [M1_验收记录.md](03_design/M1_验收记录.md)：M1 的代码验收结果、验收中改动的地方、接受的偏差、待做的真机验证清单。
- [M2_实施规格.md](03_design/M2_实施规格.md)：里程碑 M2 的实施规格：开机画面、桌面、TF 卡应用的扫描与启动、按键约定、应用接口 0.1 与开发包。
- [M2_1_实施规格.md](03_design/M2_1_实施规格.md)：M2.1 补充：关机画面、应用图标规范与默认图标、少闪刷新（换页、锁屏、唤醒不再整刷）。
- [M2_2_实施规格.md](03_design/M2_2_实施规格.md)：M2.2：桌面改版（四张小卡片、右上角电量）、系统状态与存储卡详情页、Wi-Fi 选择网络与对时、手动设置时间。
- [M2_3_实施规格.md](03_design/M2_3_实施规格.md)：M2.3：三键的系统含义，左键返回上一步、中键回主页、右键归应用；应用接口升到 0.2（新增 PosEventBack）。
- [后续开发计划.md](03_design/后续开发计划.md)：2026-12-16 起的计划：M2.4 收尾，M3 拆成设置服务、通知与对话框、电源与睡眠三步，以及 M4–M6 的安排。
- [M3_实施规格.md](03_design/M3_实施规格.md)：M3：设置服务与设置界面、网络自动连接与自动对时、应用对话框（接口 0.3）、按档位锁屏、自动关机、低电量保护；三个会话的分工与文件归属。
- [M3_验收记录.md](03_design/M3_验收记录.md)：M3 的分工与交付、验收方的改动、构建级结果、审查、接受的偏差、待做的真机测试。
- [M4_PicoLink_设计.md](03_design/M4_PicoLink_设计.md)：电脑端管理软件 PicoLink 和设备端联机服务的总体设计、分区迁移、分工、验收。
- [M4_PicoLink_协议.md](03_design/M4_PicoLink_协议.md)：PicoLink 协议 v1（发现、配对、画面、输入、APP、日志、OTA）。
- [M4_验收记录.md](03_design/M4_验收记录.md)：M4 的分工与交付、过程中的变更、审查、构建和测试结果、接受的偏差、待做的真机验收。
- [M5_实施规格.md](03_design/M5_实施规格.md)：M5 外部应用完善的规格：文件接口与权限、崩溃防护、冷启动恢复、电脑端管理应用、SDK 工具、硬件检测示例。
- [M5_验收记录.md](03_design/M5_验收记录.md)：M5 的交付、变更、复核结果、接受的偏差、待做的真机测试。
- [版本号规则.md](03_design/版本号规则.md)：每次改动升版本号、每次烧录版本必须变大的规则，以及检查工具。
- [设置菜单整理.md](03_design/设置菜单整理.md)：设备设置菜单从 3 页合并成 5 个分组的规格和验收记录。
- [PicoLink_UI_墨水屏风格.md](03_design/PicoLink_UI_墨水屏风格.md)：PicoLink 像素墨水屏界面和异形窗口的规范与验收记录。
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
