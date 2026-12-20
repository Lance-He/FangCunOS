# 小纸 Pico 项目规则（FangCunOS / 方寸）

## 名字（用户 2026-12-20 规定）

- 系统叫 FangCunOS（中文“方寸”，原名 PicoOS），工程在 `fangcunos/`；电脑端工具叫 FCLink（原名 PicoLink），工程在 `fclink/`；代码前缀是 `fc_` / `FC_` / `Fc`（原 `pos_`）。
- 硬件层的名字不改：“小纸 Pico”“Read Pico”、`read_pico_*`、设备名 `Pico-XXXX`，以及官方固件、官方驱动里的一切名字。

## 版本号（用户 2026-12-20 规定）

- 每次改动都要升版本号：大功能把第二段加 1、第三段归零；小功能、调整、修问题把第三段加 1。
- 每次烧录（USB 或 Wi-Fi 升级）的固件版本号必须比上一次烧录的大。烧录脚本会检查，不通过就不烧。
- FangCunOS 版本在 `fangcunos/CMakeLists.txt` 的 `PROJECT_VER`；FCLink 版本在 `fclink/src-tauri/tauri.conf.json`、`fclink/src-tauri/Cargo.toml`、`fclink/package.json` 三处。
- 细则见 `docs/03_design/版本号规则.md`。

## 硬件红线

- `firmware/` 和 `dot_open_platform/` 是只读留档；`fangcunos/components/vendor/` 是官方驱动的原样拷贝，不能改。
- 不写 PMU 的任何配置（包括 VCOM），不改刷新波形；否则会永久损坏屏幕。
- 不写 0x0 和 0x8000，不整片擦除闪存，不格式化 TF 卡，不调用 `nvs_flash_erase`。
- 烧录前必须得到用户确认。
