# 小纸 Pico 工作区

硬件：小纸 Pico（Read Pico，型号 `RDP-G01-W`，ESP32-S3 + 4.7 英寸墨水屏）。本工作区用于在官方驱动之上开发自研 OS：FangCunOS（中文名“方寸”，原名 PicoOS），以及配套的电脑端管理软件 FCLink（原名 PicoLink）。2026-12-20 改名，说明见 [docs/README.md](docs/README.md)。

## 目录

| 路径 | 内容 | 规则 |
| :--- | :--- | :--- |
| `docs/` | 全部文档，入口见 [docs/README.md](docs/README.md) | 自有文档可改；`02_official_mirror/` 只读 |
| `firmware/` | 官方演示固件仓库 `MindReset/read_pico_firmware @ 6a247cc` | **留档，不修改** |
| `dot_open_platform/` | 官方开放硬件资料仓库 `MindReset/dot_open_platform @ 64cf59e` | **留档，不修改** |
| `fangcunos/` | 自研 OS FangCunOS 的源码工程（固件、应用 SDK、工具） | 固件代码只写在这里；`components/vendor/` 是官方驱动的原样拷贝，不能改 |
| `fclink/` | 电脑端管理软件 FCLink（Tauri + React） | 电脑端代码只写在这里 |

## 必读

1. 技术方案与开发计划：[docs/03_design/FangCunOS_技术方案.md](docs/03_design/FangCunOS_技术方案.md)
2. 硬件手册：[docs/01_hardware/小纸Pico_硬件详细资料.md](docs/01_hardware/小纸Pico_硬件详细资料.md)

## 硬件红线（任何代码都不得违反）

屏幕电源参数（面板 VCOM）出厂时已逐机标定并写入 PMU，**只读不写**，改写可能永久损坏硬件。具体禁止项与工程上的强制手段见技术方案第 4 章。
