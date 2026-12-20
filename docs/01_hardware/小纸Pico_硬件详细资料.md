# 深圳思维重置科技 · 小纸 Pico（Read Pico）硬件详细技术资料手册

> **文档说明**：本文档综合 **产品实物外包装及随附说明卡实拍信息**、**思维重置官方文档（`dot.mindreset.tech/docs/read_0`，源码 `MindReset/dot_web_docs @ f9d0746`）**、**开源硬件平台资料（`MindReset/dot_open_platform @ 64cf59e`）** 以及 **官方出厂开源固件底层驱动与 PMU 数据手册（`MindReset/read_pico_firmware @ 6a247cc`）** 交叉核对整理而成（最近同步核对日期：**2026-12-14**），完整记录小纸 Pico 开发板的芯片选型、电气参数、引脚映射、总线协议、使用维护与开发注意事项。

---

## 目录

1. [产品基础与铭牌信息](#1-产品基础与铭牌信息)
2. [包装实拍与官方底层资料交叉核对](#2-包装实拍与官方底层资料交叉核对)
3. [系统硬件架构拓扑](#3-系统硬件架构拓扑)
4. [板载核心元器件清单（BOM 级芯片选型）](#4-板载核心元器件清单bom-级芯片选型)
5. [各子系统详细硬件参数](#5-各子系统详细硬件参数)
   - [5.1 主控处理器与片上/板载存储](#51-主控处理器与片上板载存储)
   - [5.2 墨水屏显示模组与并行总线时序](#52-墨水屏显示模组与并行总线时序)
   - [5.3 屏幕电源管理（SY7636ARMC）与 VCOM 机制](#53-屏幕电源管理sy7636armc与-vcom-机制)
   - [5.4 触控面板与按键交互系统](#54-触控面板与按键交互系统)
   - [5.5 整机电源管理协处理器（CW32L010F8U6 PMU）](#55-整机电源管理协处理器cw32l010f8u6-pmu)
   - [5.6 电池组、充电管理与电量曲线](#56-电池组充电管理与电量曲线)
   - [5.7 传感器、音频、TF 卡扩展与无线连接](#57-传感器音频tf-卡扩展与无线连接)
   - [5.8 工业设计与物理机械规格](#58-工业设计与物理机械规格)
6. [完整引脚映射与 I2C 总线总表](#6-完整引脚映射与-i2c-总线总表)
   - [6.1 ESP32-S3 主控 GPIO 完整分配表](#61-esp32-s3-主控-gpio-完整分配表)
   - [6.2 共享 I2C 总线从机设备表](#62-共享-i2c-总线从机设备表)
   - [6.3 FCA9555 16 位 IO 扩展引脚映射表](#63-fca9555-16-位-io-扩展引脚映射表)
   - [6.4 CW32L010F8U6（QFN20）PMU 芯片引脚定义表](#64-cw32l010f8u6qfn20pmu-芯片引脚定义表)
7. [按键操作与双色 LED 灯光状态矩阵](#7-按键操作与双色-led-灯光状态矩阵)
8. [固件烧录、调试与硬件保护红线](#8-固件烧录调试与硬件保护红线)
9. [官方使用维护、环保合规与保外维修价目](#9-官方使用维护环保合规与保外维修价目)
10. [官方本地资料库与社区系统生态](#10-官方本地资料库与社区系统生态)

---

## 1. 产品基础与铭牌信息

| 属性 | 规格记录 | 来源依据 |
| :--- | :--- | :--- |
| **中文产品名称** | 小纸 Pico / 小纸 Pico 开发板 (CNC) | 包装盒背面铭牌、官方固件规范 |
| **英文/日文名称** | Read Pico | 官网及官方固件 `AGENTS.md` |
| **包装视觉标识** | `小纸 Pico✦`（右上角带四角星徽标） | 包装盒背面与盒舌印刷 |
| **硬件产品型号** | `RDP-G01-W` | 包装盒背面铭牌、官方网站 |
| **内部研发代号** | `Read/0` / `read_0`（仅作文档 URL 与内部代号，不用于对外产品名） | 说明卡 URL `docs/read_0`、官方仓库 |
| **产品定位** | 面向嵌入式与墨水屏开源固件开发者的 4.7 英寸高分辨率电子纸开发板 | 随附说明卡、官方仓库 |
| **生产企业** | 深圳思维重置科技有限公司（MindReset） | 包装盒正反面 |
| **企业地址** | 深圳市龙岗区南湾街道下李朗社区布澜路 17 号富通海智科技园 3 栋 1212 室 | 包装盒背面铭牌 |
| **屏幕模组企业** | 深圳秋田微电子股份有限公司（AVD） | 包装盒背面铭牌 |
| **额定输入规格** | `5V ⎓ 1.8A`（9 W，USB Type-C 接口供电与快充） | 包装盒背面铭牌 |
| **整机物理尺寸** | `117.5 × 66.2 × 7.3 mm` | 包装盒背面铭牌、官网规格 |
| **产品净重** | `91 g`（官方公差标称 `91 ± 2 g`） | 包装盒背面铭牌、官网规格 |
| **标准包装清单** | 小纸 Pico 开发板 × 1（出厂内置硬件自检/演示固件与预装可更换电池组）、固件烧录说明卡 × 1（**不含 microSD 存储卡**，需自行选配；官网另提供可选 0.65 mm PP 超薄清透保护壳） | 包装盒背面铭牌、官网产品页及 FAQ |

---

## 2. 包装实拍与官方底层资料交叉核对

以下将实物包装（正面卖点、背面参数、内部固件烧录说明卡）与官方开源固件源码及芯片级手册进行逐项比对与补全：

| 核对维度 | 包装盒 / 说明卡印刷内容 | 官方文档与底层源码核对结论及深度补全 | 状态 |
| :--- | :--- | :--- | :---: |
| **产品名称与星标** | 盒面印 `小纸 Pico✦`，铭牌写 `小纸 Pico 开发板 (CNC)` | 右上角 `✦` 为品牌系列装饰星标（非独立 Plus 硬件分支）；`(CNC)` 指一体式 CNC 精密铣削磨砂铝合金中框工艺，主板硬件型号统一为 `RDP-G01-W`。 | ✅ 一致 |
| **MCU 与主频** | `ESP32-S3`（Xtensa® 32 位 LX7 双核，含 AI 向量指令） | 确认搭载 ESP32-S3，CPU 默认运行于 **240 MHz**，开启 64 KB D-Cache（64B 行宽）；`epdiy` 渲染路径使用了 S3 向量指令加速。 | ✅ 一致（已补主频） |
| **Flash 与 PSRAM** | `512 KB SRAM`、`8 MB PSRAM`、`16 MB Flash` | 确认为 **8 MB Octal（八线）PSRAM** + **16 MB NOR Flash（恒烁 Zbit `ZB25VQ128`，ID `0x5E4018`）**；两者共享 MSPI 时钟域，通过写 Flash SR3-bit5 开启 HPM 高性能模式同步运行于 **120 MHz**。 | ✅ 一致（已补型号） |
| **显示屏参数** | `4.7 英寸` / `4.70" Display`、原生 `16 灰度`、屏幕企业 `深圳秋田微电子` | 底层面板型号为 **`E0470A01`**（40-pin 接口），物理分辨率 **`1216 × 684`**（竖屏逻辑分辨率 **`684 × 1216`**），像素密度约 **297 PPI**，无前光阅读灯，走 ESP32-S3 LCD 外设 **16-bit 并口**高速驱动。 | ✅ 一致（已补分辨率） |
| **面板盖板材质** | 具有蚀刻抗反射工艺与抗指纹涂层的旭硝子玻璃 | 确认为日本旭硝子（AGC）高强铝硅玻璃正面盖板（AG 防眩光微蚀刻 + AF 疏油抗指纹涂层），机身背面为光面玻璃背板。 | ✅ 一致 |
| **触控与三键** | 说明卡写“多点触控与 3 个触摸按键”；外盒正面写 `2-Point Touch and 3 Keys` 且底部印 `— ○ —` 图标 | 触控芯片为 **海栎创 `CST836U`**（I2C `0x15`），实际硬件支持 **2 点触控**；屏下 3 个按键（`KEY1/KEY2/KEY3`）是触控玻璃向下延伸的电容感应区（虚拟坐标 `y ≥ 1300`），位置对应盒面底部 `— ○ —` 示意。 | ✅ 核清（两点触控） |
| **整机 PMU** | `武汉芯源 CW32L010 (定制固件)` | 具体硅片型号为 **`CW32L010F8U6`**（QFN20 3×3 mm），I2C 地址 `0x2A`，运行 `read_pico_pmu` 定制固件（文档版 v1.0.8，部分量产真机实测为 v1.0.9，通信协议 v1.1）。 | ✅ 一致（已补后缀） |
| **屏幕 PMIC** | 说明卡 `矽力杰 SY7636ARMC`；外盒 `SY7636A Display PMIC` | `SY7636ARMC` 为矽力杰 `SY7636A` 的完整订货料号（I2C 地址 `0x62`）。注意：面板 VCOM 标定值存储在 CW32 PMU 中，开机由 ESP32 读取后配置驱动。 | ✅ 一致 |
| **加速度传感器** | `士兰微 SC7A20HTR` | `SC7A20HTR` 为 `SC7A20H` 卷带封装完整料号（I2C 地址 `0x19`），`INT1` 接 `GPIO1`（RTC 唤醒脚），支持拿起唤醒、敲击与横竖屏朝向检测。 | ✅ 一致 |
| **电池与快充** | `2050mAh LCO 电池组` / `2050 mAh LCO Fast Charge` / `5V⎓1.8A` | 可更换钴酸锂（LCO）电池包，板载独立充电管理芯片 **`LY4566-420`**（包装未印出该型号），充电状态由 CW32 PMU 实时监测。 | ✅ 一致（已补充电 IC） |
| **外部存储** | `支持 microSD 存储卡` | 采用 **1-bit SDMMC** 总线（40 MHz High-Speed 模式），固件支持 FAT32 / exFAT 文件系统（官方网页建议 ≤512 GB FAT32，SDXC 协议理论上限 2 TB）。 | ✅ 一致 |
| **包装未列出的关键硬件** | *（包装盒与说明卡均未提及）* | 源码与原理图注释确认板载还有：<br>1. **徕飞 `FCA9555`** 16 位 I2C GPIO 扩展芯片（地址 `0x24`）<br>2. **无源蜂鸣器** 及 **`AO3400A` MOSFET** 驱动电路（接 `GPIO2`）<br>3. **红/白双色 PWM 状态指示灯**（由 CW32 PMU 直接驱动） | 🔍 源码深度补全 |
| **按键与灯光细微差异** | 说明卡简写：<br>• 开机：`白色亮起 1 次`<br>• 10s 强关：`红色闪烁 1 次`<br>• 下载模式：`红 - 白 - 红` | PMU v1.0.8 固件手册精确时序：<br>• 冷上电自检：红 150ms→灭 150ms→白 150ms；主机就绪开机白闪 250ms<br>• 关机序列：红闪 150ms × 4（低电拒开机为红闪 2 下；复位为红闪 250ms × 1）<br>• 下载模式（短按×2 + 长按 3s）：0.15s × 7 交替 `灭-白-灭-红-灭-白-灭`<br>• 按满 8s 仅发 I2C `KEY_FORCE_OFF` 事件通知 ESP32 协作关机，按满 10s PMU 才硬件强制断电。 | 🔍 精确时序补全 |

---

## 3. 系统硬件架构拓扑

```mermaid
flowchart LR
    subgraph Power["供电与 PMU 域（常供电）"]
        USBC["USB-C 接口<br/>5V ⎓ 1.8A 输入"]
        BAT["可更换 LCO 电池组<br/>2050 mAh"]
        CHG["LY4566-420<br/>充电管理 IC"]
        PMU["CW32L010F8U6<br/>整机 PMU (I2C 0x2A)"]
        PWRKEY["侧边电源键<br/>(无独立 BOOT/RST 键)"]
        LED["红/白双色指示灯<br/>(PWM 呼吸/闪烁)"]
    end

    subgraph Host["主控计算域（ESP_EN 控制）"]
        S3["ESP32-S3 双核 LX7 @ 240MHz<br/>512KB SRAM + 8MB Octal PSRAM @ 120MHz"]
        FLASH["Zbit ZB25VQ128<br/>16MB Flash @ 120MHz HPM"]
    end

    subgraph Peripherals["板载外设与扩展域"]
        IOE["FCA9555 IO 扩展<br/>(I2C 0x24)"]
        SY["SY7636ARMC<br/>屏电源 PMIC (I2C 0x62)"]
        EPD["4.7寸墨水屏 E0470A01<br/>1216×684 · 16 灰阶 (秋田微)"]
        TP["CST836U 触控 IC<br/>两点触控 + 屏下电容三键 (I2C 0x15)"]
        IMU["SC7A20HTR<br/>三轴加速度计 (I2C 0x19)"]
        SD["microSD 卡槽<br/>(1-bit SDMMC @ 40MHz)"]
        BUZ["AO3400A + 无源蜂鸣器"]
    end

    USBC --> CHG
    BAT <--> CHG
    CHG -- "CHARGE_STATUS (PB00)" --> PMU
    BAT -- "分压采样 33k/100k (PA03)" --> PMU
    PWRKEY -- "PB02 低有效" --> PMU
    PMU --> LED
    PMU -- "ESP_EN (PA00) / ESP_BOOT (PA04)" --> S3
    USBC <-->|"USB Serial/JTAG (D+/D-)"| S3
    S3 <-->|"MSPI 120MHz"| FLASH

    S3 <-->|"共享 I2C 400kHz (SCL:40, SDA:39)"| PMU
    S3 <-->|"共享 I2C 400kHz"| IOE
    S3 <-->|"共享 I2C 400kHz"| SY
    S3 <-->|"共享 I2C 400kHz"| TP
    S3 <-->|"共享 I2C 400kHz"| IMU

    PMU -- "CW_INT (P0.2)" --> IOE
    IOE -- "INT# (GPIO41)" --> S3
    IOE -- "SY_EN(P0.3) / VCOM_EN(P0.4) / PGOOD(P0.5)" --> SY
    IOE -- "MODE(P0.0) / XOE(P0.1)" --> EPD
    IOE -- "TP_RST(P0.7)" --> TP
    IOE -- "SD_CD(P0.6)" --> SD

    S3 -->|"16-bit LCD 并口 (D0-D15 + 5 控制线)"| EPD
    SY -->|"正负高压轨 & VCOM"| EPD
    TP -- "TP_INT# (GPIO43)" --> S3
    IMU -- "INT1 (GPIO1 / RTC唤醒)" --> S3
    S3 <-->|"CLK:38 / CMD:42 / D0:44"| SD
    S3 -->|"GPIO2 PWM"| BUZ
```

---

## 4. 板载核心元器件清单（BOM 级芯片选型）

| 功能模块 | 芯片完整型号 / 料号 | 制造商 | 封装 / 规格 | 接口与地址 | 核心职责说明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **主控 SoC** | `ESP32-S3` | 乐鑫科技（Espressif） | QFN | 原生 USB / LCD / SDMMC / I2C | 双核 Xtensa LX7 @ 240 MHz、Wi-Fi / BLE 5.0、PIE 向量加速、16-bit 并口刷屏 |
| **板载 NOR Flash** | `ZB25VQ128` | 恒烁半导体（Zbit） | 16 MB (128 Mbit) | MSPI (JEDEC ID `0x5E4018`) | 存储 Bootloader、分区表、固件及 FAT 存储区；写 SR3-bit5 开启 120 MHz HPM 模式 |
| **板载 PSRAM** | 8 MB Octal PSRAM | 乐鑫合封 / 板载八线 | 8 MB (64 Mbit) | Octal MSPI @ 120 MHz | 存放 4bpp 墨水屏帧缓冲、TTF 字形缓存、EPUB/图片解码缓冲与 Wi-Fi 网络栈缓冲 |
| **墨水屏显示模组** | `E0470A01` 定制模组 | 深圳秋田微电子（AVD） | 4.70" / 40-pin FPC | 16-bit 并口源极/栅极驱动 | 1216×684 分辨率（297 PPI）、原生 16 级灰阶、AGC 蚀刻防眩光防指纹玻璃盖板 |
| **整机电源管理 (PMU)** | `CW32L010F8U6` | 武汉芯源半导体 | QFN20 (3.0×3.0 mm) | I2C `0x2A` + `CW_INT` | 常供电协处理器（Cortex-M0+），管理 `ESP_EN`/`ESP_BOOT`、电池采样、RTC/闹钟、双色灯、电源键及 VCOM 出厂参数存储 |
| **屏幕电源芯片 (PMIC)** | `SY7636ARMC` (`SY7636A`) | 矽力杰（Silergy） | QFN | I2C `0x62` + IOE 控制线 | 产生墨水屏驱动所需的正负高压电源轨、VCOM 基准电压输出、各轨 UVP/SCP/OTP 故障监测及片上温度传感器 |
| **16 位 IO 扩展器** | `FCA9555` | 徕飞（Nyfea） | 16-bit GPIO (兼容 PCA9555) | I2C `0x24` (`A2=1,A1=0,A0=0`) | Port-0 管理墨水屏 `MODE`/`XOE`、屏电源 `SY_EN`/`VCOM_EN`/`PGOOD`、`CW_INT` 汇总、SD 卡检测 `SD_CD`、触控复位 `TP_RST` |
| **电容触控控制器** | `CST836U` | 海栎创（Hynitron） | 自电容触控 IC | I2C `0x15` + `INT`(GPIO43) | 支持屏幕区域 2 点动态跟手报点（<5 mA）、屏下 3 颗电容按键坐标识别及 10 µA 深度睡眠 |
| **三轴加速度传感器** | `SC7A20HTR` (`SC7A20H`) | 士兰微电子（Silan） | LGA | I2C `0x19` (`SA0=VCC`) + `INT1`(GPIO1) | 实时三轴倾角、6D 朝向横竖屏识别、单击/双击敲击检测、自由落体、32 级 FIFO 及超低功耗拿起唤醒 |
| **锂电池充电管理** | `LY4566-420` | 电源管理厂商 | 4.20V 截止充电 IC | 状态脚接 PMU `PB00` | 管理 5V⎓1.8A USB-C 输入对 2050 mAh LCO 电池组的恒流/恒压快充及在位/满电状态输出 |
| **蜂鸣器驱动开关管** | `AO3400A` (`Q1`) | 通用 N-MOSFET | SOT-23 | 栅极接 `GPIO2`（`100kΩ` 下拉） | 低边开关驱动板载无源电磁蜂鸣器（配续流二极管 `D1`） |

---

## 5. 各子系统详细硬件参数

### 5.1 主控处理器与片上/板载存储

- **处理器核心**：乐鑫 **ESP32-S3**，双核 Xtensa® 32-bit LX7 微处理器，默认工作主频 **240 MHz**。
- **AI 与 SIMD 加速**：内置 Xtensa PIE（Processor Instruction Extensions）128-bit 向量指令集，支持神经网络推理、信号处理以及 `epdiy` 墨水屏 16-bit LCD 查表渲染加速。
- **内部高速缓存与内存**：
  - 片上 **512 KB SRAM**（固件配置 `Data Cache = 64 KB`、`Cache Line = 64 Bytes`，以保障逐行流式读取 PSRAM 帧缓冲时不发生预取失效）。
  - 板载 **8 MB Octal PSRAM**（八线 SPI 模式，工作频率 **120 MHz**；相较常规 80 MHz 下约 32 MB/s 的有效带宽瓶颈，120 MHz 大幅提升了高刷墨水屏渲染吞吐量）。
- **板载 Flash 与 HPM 高性能模式**：
  - 芯片型号：**恒烁（Zbit）`ZB25VQ128`**，容量 **16 MB**，JEDEC ID `0x5E4018`（真机 `COM6` 实测校验：`ESP32-S3 QFN56 rev v0.2`、`40 MHz` 晶振、合封 `8 MB AP_3v3 Octal PSRAM`、`Zbit 0x5E 0x4018 16 MB 3.3V quad`）。
  - 工作频率：**120 MHz**（由于 ESP32-S3 的 Flash 与 PSRAM 共用 MSPI 时钟域，PSRAM 运行于 120 MHz 时 Flash 必须同步运行于 120 MHz）。
  - **板级配置区分**：官方 `sdkconfig.defaults` 中的 120 MHz Flash / PSRAM 时序依赖板上实际 Flash 型号；仓库中的 `sdkconfig.ci` 使用默认时序，**仅用于 CI 编译回归检查，未在真机设备上验证**，切勿将这套板级配置直接挪用于其它硬件。
  - **HPM 补丁机制**：ESP-IDF 默认仅内置了同厂 8 MB 型号 `0x5E4016` 的 HPM 表；小纸 Pico 板级支持包（`read_pico_flash_hpm.c`）在 Bootloader/IRAM 中通过发送 `0x50`（易失性状态寄存器写使能）并置位 **状态寄存器 3（SR3）的 HPF 位（bit5，偏移 4）** 激活 `ZB25VQ128` 的 >104 MHz 高性能模式（掉电自动失效，不改写非易失位）。
- **出厂 16 MB Flash 默认分区表（`partitions_16M.csv`）**：

| 分区名 (`Name`) | 类型 (`Type`) | 子类型 (`SubType`) | 起始偏移 (`Offset`) | 大小 (`Size`) | 用途说明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `bootloader` | — | — | `0x000000` | ~32 KB | 二级引导程序 |
| `partition_table` | — | — | `0x008000` | 4 KB | 分区表描述 |
| `nvs` | `data` | `nvs` | `0x009000` | `0x005000` (20 KB) | 保存睡眠模式、字体路径、Wi-Fi 凭据与自检记录（**不存 VCOM**） |
| `phy_init` | `data` | `phy` | `0x00E000` | `0x001000` (4 KB) | 射频校准初始化数据 |
| `factory` | `app` | `factory` | `0x010000` | `0x400000` (4 MB) | 主应用程序固件区（烧录 App 必须对齐 `0x10000`） |
| `storage` | `data` | `fat` | `0x410000` | `0x500000` (5 MB) | 内置 FAT 文件系统存储区（无 TF 卡时可传单文件 ≤1 MB 图书） |

---

### 5.2 墨水屏显示模组与并行总线时序

- **面板型号**：**`E0470A01`**（由深圳秋田微电子股份有限公司供应定制模组，40-pin FPC 接口）。
- **几何与光学规格**：
  - **对角线尺寸**：4.70 英寸（单色黑白灰电子纸，**无前光阅读灯**，纯环境光反射显示）。
  - **物理分辨率**：`1216 × 684` 像素（横屏原生扫描几何：$H = 1216$ 源极列，$V = 684$ 栅极行）；官方固件默认旋转为倒置竖屏（`EPD_ROT_INVERTED_PORTRAIT`），逻辑UI坐标系为 **`684 × 1216`**。
  - **像素密度**：约 **297 PPI**。
  - **灰阶能力**：原生 **16 级灰阶**（4 bpp 帧缓冲，全屏单帧原始位图大小 $1216 \times 684 / 2 = 415,872\text{ Bytes} \approx 406.1\text{ KB}$）。
  - **盖板玻璃**：旭硝子（AGC）高强度铝硅玻璃，表面具有微蚀刻防眩光（AG, Anti-Reflective/Anti-Glare）工艺与防指纹（AF, Anti-Fingerprint）涂层。
- **16-bit 并行总线与扫描时序（ESP32-S3 LCD_CAM 外设驱动）**：
  - 区别于传统低速 SPI 墨水屏，本板利用 ESP32-S3 的硬件 **LCD 外设 + DMA** 输出 **16-bit 并行源极数据（`D0`~`D15`）**（每像素每相位占 2-bit 动作码：保持/压黑/擦白，单时钟周期并行推送 $p = 8$ 个像素，$L_{DL} = 1216 / 8 = 152$ 个时钟）。
  - **像素时钟（PCLK / `XCL`）范围**：板级支持 **12 MHz ~ 24 MHz**（默认锁定在实测最稳定的 **18 MHz**；当双核争抢 PSRAM 带宽导致 `EPD_DRAW_EMPTY_LINE_QUEUE` 欠载保护触发时，固件会自动回退至安全频率 **12 MHz**）。
  - **行消隐硬件下界**：$T(L_{SL}) \ge 0.3\ \mu\text{s}$，$T(L_{BL}) \ge 0.8\ \mu\text{s}$，$L_{EL} \ge 4\text{ clocks}$，栅极导通上限 $T(L_{GONL}) \approx 13.4\ \mu\text{s}$。
  - **双扫描档位与波形表（单一 0~50 °C 设计温区，标定帧周期 $11,090\ \mu\text{s} \approx 90\text{ Hz}$）**：
    - `SCAN_FULL`（标准帧周期档）：将多余行时间填充至行尾 `L_EL` 以凑齐 $11.09\text{ ms}$ 帧周期。配合裁剪版默认表 `E0470_WAVEFORM`（**GC16 36 相 / GL16 37 相**，整屏全刷耗时约 **430 ms**）、快速 8 灰阶表 `E0470_GRAY8_WAVEFORM`（**30 相**，整屏约 **360 ms**）或原厂完整表 `E0470_FULL_WAVEFORM`（**GC16/GL16 各 48 相，DU 20 相**）。
    - `SCAN_FAST`（最短合法行周期档）：压榨至面板规格允许的最短行周期，配合开机动态生成的 8 帧短波形 `E0470_FOLLOW_WAVEFORM` 或软件逐相位追踪的 **连续 DU（Continuous DU）**，实现高帧率触摸笔迹跟手与实时传感器读数刷新。

---

### 5.3 屏幕电源管理（SY7636ARMC）与 VCOM 机制

- **芯片型号**：矽力杰 **`SY7636ARMC`**（驱动内简称 `SY7636A`，7 位 I2C 地址 **`0x62`**）。
- **硬件连接特殊性**：
  - `SY_EN`（芯片总使能）、`VCOM_EN`（公共电极电压开关）与 `PGOOD`（电源轨就绪开漏指示）**均不直连 ESP32-S3，而是挂载在 `FCA9555` 的 Port-0 上**（分别为 `P0.3`、`P0.4`、`P0.5`）。
  - **当 `SY_EN` 为低电平时，`SY7636A` 处于断电态，不会应答 I2C 总线（NACK）**；因此 I2C 全总线设备普查必须在调用电源轨上电（`SY_EN=1`）之后执行。
  - **I2C 读时序注意**：`SY7636A` 需要“写寄存器地址 + **STOP** + 重新 START 读数据”，不可使用强制 Repeated START 的读法。
- **VCOM 公共电压存储与门控设计**：
  - 每块墨水屏的出厂最佳 **VCOM 标定值（绝对值 mV，合法区间 `500 ~ 2500 mV`，步进 `10 mV`，板级默认初始参考值 `1290 mV` 即 `-1.29 V`）唯一存储在 CW32L010 PMU 的 `0xFE00` 闪存维护页中**。
  - 主机每次冷启动通过 PMU 命令 `VCOM_GET (0x0510)` 读取一次并配置驱动，**不写入 ESP32 NVS，也不允许在常规应用层改写**。
  - **空闲防压黑门控**：屏幕电源轨在无刷新操作 **8 秒**（`RAILS_IDLE_TIMEOUT_MS`）后自动关闭省电；在 8 秒保轨等待期间，`VCOM_EN` 严格跟随扫描状态门控（仅在扫描前拉高并等待 `2000 µs` 建立，扫描结束立即拉低），防止空闲期间 VCOM 常开将画面缓慢压黑。

---

### 5.4 触控面板与按键交互系统

1. **屏幕两点电容触控（海栎创 `CST836U`）**：
   - **I2C 地址**：`0x15`（写 `0x2A`，读 `0x2B`，400 kHz），供电范围 `2.8 V ~ 3.6 V`。
   - **中断与复位脚**：`TP_INT#` 接 ESP32-S3 **`GPIO43`**（与 UART0 `TXD0` 复用，开漏低有效，FPC 排线侧配有 `10 kΩ` 硬件上拉电阻）；`TP_RST` 接 **`FCA9555 P0.7`**。
   - **功耗与唤醒特性**：
     - 动态报点模式（寄存器写 `0xFE00`）：支持最多 **2 点同时报点**（按下/抬起/移动），典型工作电流 **< 5 mA**。
     - 深度睡眠模式（寄存器写 `0xA503`）：典型静态电流仅 **10 µA**；**进入深睡后芯片彻底停止应答 I2C**，唯一唤醒途径是通过 `FCA9555 P0.7` 输出低脉冲复位（`TP_RST` 拉低 ≥10 ms 再释放），等待芯片启动后重新写入 `0xFE00`。
2. **正面屏下 3 颗电容触摸按键（`KEY1` / `KEY2` / `KEY3`）**：
   - **物理结构**：触控玻璃感应层比墨水屏显示区更长，屏幕正下方边框（包装盒正面底部印有 `—`、`○`、`—` 三个标志处）集成了 3 个独立电容按键感应区，统一由 `CST836U` 扫描上报坐标。
   - **坐标映射规律**（竖屏 `684 × 1216` 坐标系下）：
     - 显示区最大纵坐标为 $y = 1216$；固件以 **`y ≥ 1300`**（`UI_KEY_AREA_TOP`）作为屏下按键区的分界线，避免与屏幕底栏误触冲突。
     - 实测三键触控中心纵坐标约为 **`y ≈ 1500`**，横向间距 `pitch = 160`：
       - **左键 `KEY1`（`—`）**：中心 $x \approx 80$（官方演示固件中默认用于“上一页/页面自定义键”）
       - **中键 `KEY2`（`○`）**：中心 $x \approx 240$（默认全局“整屏 GC16 强刷除残影”；阅读页为工具条，长按 500 ms 呼出主菜单）
       - **右键 `KEY3`（`—`）**：中心 $x \approx 400$（默认全局“一级菜单开关把手”；阅读页为下一页）
3. **侧边物理电源键 & 无 BOOT/RESET 键设计**：
   - 机身仅设 **1 颗侧边实体电源按键**，直连 `CW32L010F8U6` 的 **`PB02`**（低电平有效，30 ms 硬件消抖），开机状态下按键事件由 PMU 通过 I2C 事件队列与 `CW_INT` 通知 ESP32-S3。
   - **整板无独立的物理 BOOT 键或 RESET 键**：日常 USB-C 烧录由 `esptool` 通过原生 USB Serial/JTAG 自动拉入下载模式；极端情况下可通过电源键组合（**开机态短按 2 次 + 长按 ≥3 秒**）由 PMU 硬件接管 `ESP_BOOT` 与 `ESP_EN` 强制进入 ROM 下载模式。

---

### 5.5 整机电源管理协处理器（CW32L010F8U6 PMU）

小纸 Pico 设计了独立的常供电微控制器作为智能 PMU，主机 ESP32-S3 仅在 `ESP_EN = 1` 时得电工作：

- **硅片与内核参数**：
  - 型号：**武汉芯源半导体 `CW32L010F8U6`**（ARM® Cortex®-M0+ 内核，QFN20 `3.0 × 3.0 mm` 封装）。
  - 时钟与存储：内部高速时钟 `HSI/6 = 8 MHz`（无外部晶振），内部低速时钟 `LSI ≈ 32 kHz`（供给独立看门狗 IWDT 与 RTC 走时，精度约 ±1~2%，主机启动后通过 `TIME_SYNC` 校时）；内置 **64 KB Flash**（末页 `0xFE00` 固定为 32 字节非易失维护数据页，含 VCOM、循环次数、电池更换次数与 UID）与 **4 KB SRAM**。
  - 电气与超低功耗：工作电压范围 `1.62 ~ 5.5 V`（板载 `VDD ≈ 3.3 V`），工作温度 `-40 ~ +85 °C`；当主机断电/软睡、未充电、按键与 LED 空闲且 I2C 静默 ≥15 秒时，CW32 自动进入 **DeepSleep（典型电流仅 `0.3 ~ 1.2 µA`）**。
- **定制协议规格（`read_pico_pmu`）**：
  - **I2C 从机地址**：7 位地址 **`0x2A`**（写 `0x54`，读 `0x55`，400 kHz，小端字节序）。
  - **版本标识**：设备 ID `0x3201`，IDENTITY 魔数 `"PMU1"`，协议版本 **v1.1**，固件版本 **v1.0.8**（`build_hash 20260905`，部分出厂批次实测为 **v1.0.9**），硬件修订号 `hw_revision = 1`。
  - **帧校验与幂等机制**：命令帧与响应帧固定 **64 字节**（`magic = 0xA5`，最大负载 44 字节），采用 **CRC16-CCITT-FALSE**（多项式 `0x1021`，初值 `0xFFFF`）强校验；以 `(session_id = boot_id, sequence)` 作为幂等键缓存最近 4 条请求；断电/复位/进下载等高危状态切换采用 **`PREPARE (0x0300)` + `COMMIT (0x0301)`** 两阶段令牌机制（Token 有效期 2 秒）。
  - **I2C 寄存器窗口速查**：
    - `0x00 IDENTITY`（32B 只读）：魔数、协议/固件版本、`boot_id`、能力位与 CRC16
    - `0x20 STATUS`（64B 只读）：`power_state`、`wake_reason`、标志位、电池电压 mV、千分比电量 `soc_permille`、片内温度（0.01 °C 分辨率）、充电状态、按键/LED 状态、运行毫秒数等
    - `0x60 DIAG`（32B 只读）：I2C 接收计数、总线恢复、CRC 错误、FIFO 溢出、深睡次数等诊断计数器
    - `0x80 CMD`（64B 只写） / `0x81 RESP`（64B 只读）：命令下发与响应读取
    - `0x82 PEEK`（16B 只读） / `0x83 ACK`（4B 只写） / `0x84 COUNT`（1B 只读）：深度为 8 的 16 字节事件 FIFO 队列（`CW_INT` 开漏低电平指示未确认事件）
    - `0x85 QUICK_BATTERY`（8B 只读）：轻量级快速电量读取（电压 mV + SOC + 充电态 + CRC16）
- **PMU 九种电源状态机（`power_state`）**：
  - `0 OFF`（关机，`ESP_EN=0`）
  - `1 POWERING_ON`（上电过渡）
  - `2 BOOT_WAIT`（等待 ESP32 在 15 秒内发送 `HOST_READY`）
  - `3 RUNNING`（正常运行）
  - `4 SHUTDOWN_PENDING`（协作关机等待落盘，10 秒超时后强制拉低 `ESP_EN=0`）
  - `5 RESETTING`（硬复位脉冲，`ESP_EN` 拉低 250 ms）
  - `6 DOWNLOAD_MODE`（拉低 `ESP_BOOT=0` 并复位，500 ms 后释放 BOOT 进入烧录态）
  - `7 FAULT`（故障预留）
  - `8 SOFT_SLEEP`（软睡：拉低 `ESP_EN=0` 给 ESP32 彻底断电，但保留“短按电源键即刻重新拉高开机”与“RTC 闹钟定时开机”能力）

---

### 5.6 电池组、充电管理与电量曲线

- **电池规格**：随附 **2050 mAh 可更换钴酸锂离子（LCO, Lithium Cobalt Oxide）电池组**（符合 GB 31241 安全标准）。
- **充电电路**：采用 **`LY4566-420`** 锂电池充电管理芯片（4.20 V 满充截止），额定 USB-C 输入 **`5V ⎓ 1.8A`**。PMU 通过 `PB00 (CHARGE_STATUS)` 引脚高频采样（运行态 20 ms / 关机未插电 100 ms）边沿脉冲以判定 `NOT_CHARGING (1)`、`CHARGING (2)` 与 `FULL_INFERRED (3)`。支持通过 RAM 配置项 `0x0501` 开启“插电自动开机”。
- **电池电压采样硬件电路**：
  - PMU 通过 `PA02 (BAT_MEASURE_EN)` 打开采样开关（稳定等待 10 ms 后读取 `PA03 BAT_ADC`，结合内部带隙基准反推 VDDA）。
  - **硬件电阻分压网络**：上臂 **`33 kΩ`**、下臂 **`100 kΩ`**，分压换算系数为 **`1.33`**（有效采样量程 `2700 ~ 4400 mV`）。
  - **自动采样周期**：开机运行态约 **30 s**，关机充电中约 **60 s**，关机未充电约 **120 s**（主机也可发 `0x0100` 触发立即采样）。
- **关键保护电压阈值（带 `100 mV` 回升滞回）**：
  - 满电查表顶点：**`4200 mV`**（`1000‰`）
  - 低电量告警（`LOW` 事件 `0x12`）：**`3500 mV`**
  - 严重低电量告警（`CRITICAL` 事件 `0x13`）：**`3300 mV`**
  - **硬件保护强制关机 / 拒绝开机门限**：**`≤ 3050 mV`**（运行中触发 PMU 发起 `reason=13` 协作关机；关机态未插充电器时拒绝开机并红灯闪烁 2 次保护电芯过放）。
- **LCO 电池组开路电压 — SOC（千分比）标定查表曲线**：

| 电池电压 (mV) | 4200 | 4100 | 4000 | 3900 | 3800 | 3700 | 3650 | 3600 | 3550 | 3450 | 3300 | 3150 | 3050 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **SOC (‰)** | 1000 | 960 | 900 | 780 | 620 | 450 | 330 | 200 | 110 | 70 | 50 | 20 | 0 |
| **百分比 (%)** | 100% | 96% | 90% | 78% | 62% | 45% | 33% | 20% | 11% | 7% | 5% | 2% | 0% |

---

### 5.7 传感器、音频、TF 卡扩展与无线连接

1. **三轴加速度传感器（士兰微 `SC7A20HTR`）**：
   - **I2C 地址**：`0x19`（`SA0 = VCC`），芯片 `WHO_AM_I = 0x11`。
   - **中断唤醒**：`INT1` 直连 ESP32-S3 **`GPIO1`**（属于 **RTC GPIO**，高电平有效，既支持浅睡 GPIO 唤醒，也支持 ESP32-S3 **EXT1 深度睡眠拿起唤醒**）。
   - **功耗控制**：默认低功耗采样率 `12.5 Hz`；不需要采样时固件调用 `power_down` 将 ODR 置 `0000`，静态电流仅约 **`0.5 µA`**。
   - **板载贴装坐标系转换公式**：芯片贴装方向相对于整机屏幕坐标系（屏幕正面朝上平放为 $+Z_d$）的映射关系为：
     $$X_d = -Y_c, \quad Y_d = -X_c, \quad Z_d = -Z_c$$
     *（桌面平放实测芯片原始读数约为 $(-5, -119, -1005)\text{ mg}$，转换至设备坐标后 $Z_d \approx +1005\text{ mg}$。）*
2. **板载无源蜂鸣器及驱动电路**：
   - **硬件拓扑**：ESP32-S3 **`GPIO2`** → N 沟道 MOSFET **`Q1 (AO3400A)`** 栅极（配 `R8 = 100 kΩ` 下拉电阻确保复位/休眠时可靠关断）；`SYS_VDD` → 无源蜂鸣器线圈 → `Q1` 漏极，并联续流二极管 `D1`。
   - **驱动模式与安全约束**：电路为直流开关级（非隔直电容/低通滤波音频放大级），支持 LEDC 方波发声、10-bit PWM 高频载波（约 78 kHz）PCM 曲谱合成以及 1-bit RMT 多声部驱动。**停止播放或欠载时必须关闭 PWM 并将 `GPIO2` 拉低（`duty = 0`），严禁以 50% 占空比表示静音，否则线圈将持续流过直流电流导致发热甚至损坏**。
3. **microSD（TF）存储卡接口**：
   - **总线协议**：ESP32-S3 **1-bit SDMMC** 模式，默认开启 **40 MHz High-Speed** 时钟以提升小文件随机读取与字形检索带宽（`CLK = GPIO38`、`CMD = GPIO42`、`D0 = GPIO44`，启用内部上拉）。
   - **插拔检测与睡眠漏电防护**：卡在位检测脚 `SD_CD` 接 **`FCA9555 P0.6`**（低电平表示已插入，高电平表示未插入）。由于板上 `SD_CLK (GPIO38)` 无外部上拉电阻，进入浅睡时固件会将 `GPIO38` 配置为下拉，防止 TF 卡时钟输入脚悬空产生漏电流。
   - **文件系统支持**：支持 FAT32 / exFAT（UTF-8 长文件名接口），官方固件默认挂载于 `/sdcard`，从 `/sdcard/fonts` 或 `/sdcard/assets/fonts` 动态加载完整中文 TTF 字库（默认推荐 `ChillDuanSansVF.ttf`，单字体文件上限 32 MiB）。
4. **无线通信与 USB-C 接口**：
   - **Wi-Fi**：IEEE 802.11b/g/n（2.4 GHz 频段，射频范围 `2402 – 2484 MHz`），支持 Station 连网与 SoftAP 自建热点（扫码局域网网页无线传书/传字体）。
   - **蓝牙**：Bluetooth Low Energy **BLE 5.0**，支持 **2 Mbps 高速 PHY**。
   - **USB-C**：直连 ESP32-S3 原生 **USB Serial/JTAG** 控制器（USB `VID = 0x303A`, `PID = 0x1001`），单口集成 5V⎓1.8A 充电、串口日志监视、固件免按键自动烧录及 JTAG 源码级调试。

---

### 5.8 工业设计与物理机械规格

- **中框工艺**：整块铝合金经 **CNC（数控精密铣削）** 一体成型，表面做细磨砂阳极氧化处理，兼具结构刚性与抗弯折能力（机身厚度仅 **7.3 mm**）。
- **正反双玻璃结构**：正面为 AGC 蚀刻防眩光 + 防指纹铝硅玻璃（与墨水屏模组全贴合纯平设计），背面为高质感光面玻璃后盖。
- **三围与重量**：`117.5 mm（长）× 66.2 mm（宽）× 7.3 mm（厚）`，带 2050 mAh 电池整机净重 **`91 g`（±2 g）**，单手握持接近卡片尺寸。
- **官方开源 3D 结构模型（CAD）**：`MindReset/dot_open_platform` 提供了整机外壳 **STEP AP242** 模型文件（[read_0-enclosure.step](../../dot_open_platform/devices/read_0/enclosure/step/read_0-enclosure.step)，Shapr3D 于 `2026-09-17` 导出，毫米单位，包含两个实体，遵循 `CERN-OHL-P-2.0` 开源硬件协议），可用于自制保护壳、桌面支架或扩展附件。注意模型不含参数化源工程、工程图或 STL 切片文件，打样前需结合实机核对壁厚与开孔公差。

---

## 6. 完整引脚映射与 I2C 总线总表

### 6.1 ESP32-S3 主控 GPIO 完整分配表

| ESP32-S3 引脚 | 信号名称 | 所属外设 / 模块 | 方向与电气特性 | 睡眠 / 复用备注 |
| :---: | :--- | :--- | :--- | :--- |
| `GPIO1` | `ACCEL_INT1` | SC7A20HTR 加速度计 | 输入（下拉，高电平/上升沿有效） | **RTC GPIO**，支持浅睡及 **EXT1 深睡拿起唤醒** |
| `GPIO2` | `BUZZER_PWM` | AO3400A (`Q1`) 蜂鸣器 | 输出（外部 `100kΩ` 下拉，高导通） | 空闲及停播时**必须输出低电平** |
| `GPIO3` | `EPD_XLE` | 墨水屏 16-bit 并口 | 输出（源极锁存使能 Latch Enable） | LCD 外设控制线 |
| `GPIO4` ~ `GPIO18` | `EPD_D0` ~ `EPD_D14` | 墨水屏 16-bit 并口 | 输出（并行数据低 15 位，共 15 根） | 连续占用 GPIO4 至 GPIO18 |
| `GPIO19` / `GPIO20` | `USB_D-` / `USB_D+` | USB-C 接口 | 双向差分（原生 USB Serial/JTAG） | `VID:0x303A, PID:0x1001`，烧录与调试主通道 |
| `GPIO21` | `EPD_XCL` | 墨水屏 16-bit 并口 | 输出（像素移位时钟 PCLK，12~24 MHz） | 默认运行于 18 MHz |
| `GPIO38` | `SD_CLK` | microSD 卡槽 (SDMMC) | 输出（40 MHz 时钟，无外部上拉） | 浅睡时软件配置下拉，防卡端输入悬空漏电 |
| `GPIO39` | `I2C_SDA` | 板级共享 I2C 总线 | 双向开漏（400 kHz） | 复用 MTCK，开机 IDF 例行 JTAG 复用警告可忽略 |
| `GPIO40` | `I2C_SCL` | 板级共享 I2C 总线 | 双向开漏（400 kHz） | 复用 MTDO，开机支持 9 个 SCL 脉冲防挂死恢复 |
| `GPIO41` | `IOE_INT#` | FCA9555 中断输出 | 输入上拉（开漏低有效，不锁存） | **非 RTC 脚**，仅支持**浅睡（Light Sleep）唤醒** |
| `GPIO42` | `SD_CMD` | microSD 卡槽 (SDMMC) | 双向（SDMMC 命令线，开内部上拉） | 1-bit SDMMC |
| `GPIO43` | `TP_INT#` | CST836U 触控中断 | 输入（开漏低有效，FPC 侧 `10kΩ` 上拉） | 复用默认 `U0TXD`（本板控制台走原生 USB 而非 UART0） |
| `GPIO44` | `SD_D0` | microSD 卡槽 (SDMMC) | 双向（SDMMC 数据线 0，开内部上拉） | 复用默认 `U0RXD` |
| `GPIO45` | `EPD_D15` | 墨水屏 16-bit 并口 | 输出（并行数据最高位 Bit 15） | 注意为 Strapping 脚，板级硬件已妥善处理电平 |
| `GPIO46` | `EPD_XSTL` | 墨水屏 16-bit 并口 | 输出（源极行起始脉冲 Start Pulse） | Strapping 脚，作 LCD 输出使用 |
| `GPIO47` | `EPD_SPV` | 墨水屏 16-bit 并口 | 输出（栅极帧起始垂直脉冲 STV） | LCD / RMT 协同信号 |
| `GPIO48` | `EPD_CKV` | 墨水屏 16-bit 并口 | 输出（栅极垂直扫描时钟 CKV） | 高电平脉宽上限默认 `13.4 µs` |

---

### 6.2 共享 I2C 总线从机设备表

总线参数：`I2C_NUM_0`（可配），`SCL = GPIO40`，`SDA = GPIO39`，速率 **`400 kHz`**。

| 7 位地址 | 8 位写/读 | 器件名称 | 在线应答前提与特殊总线时序要求 |
| :---: | :---: | :--- | :--- |
| `0x15` | `0x2A` / `0x2B` | **CST836U** 触控芯片 | 正常态应答；**进入 DeepSleep (`0xA503`) 后不响应 I2C**，须经 `FCA9555 P0.7` 脉冲复位唤醒 |
| `0x19` | `0x32` / `0x33` | **SC7A20HTR** 加速度计 | 常在线（`SA0=VCC`）；`WHO_AM_I (0x0F)` 返回 `0x11`，支持 Repeated START |
| `0x24` | `0x48` / `0x49` | **FCA9555** IO 扩展器 | 常在线（地址脚 `A2=1, A1=0, A0=0`）；**读寄存器必须使用 Repeated START** |
| `0x2A` | `0x54` / `0x55` | **CW32L010F8U6** PMU | 主机运行态常在线；兼容 Repeated START 与 STOP-then-read；PMU 进入 DeepSleep 后暂停应答 |
| `0x62` | `0xC4` / `0xC5` | **SY7636ARMC** 屏电源 | **仅在 `FCA9555 P0.3 (SY_EN) = 1` 时应答 I2C**；**读操作需先 STOP 再发读事务**（勿用 Repeated START） |

> **I2C 软复位防挂死说明**：通过 USB 仅复位 ESP32-S3 时不会切断外设电源，若复位瞬间 `CST836U` 或 `CW32` 正处于发送 ACK/低电平数据位途中，会将 `SDA` 拉死导致超时。因此板级初始化（`i2c_bus_recover`）会在挂载 I2C 驱动前手动翻转最多 **9 个 `SCL` 时钟脉冲 + `STOP` 条件** 以释放总线。

---

### 6.3 FCA9555 16 位 IO 扩展引脚映射表

芯片默认运行方向配置：`CFG0 = 0x64`（二进制 `0110_0100`，即 `P0.2 / P0.5 / P0.6` 为输入，其余 5 脚为输出），`CFG1 = 0xFF`（Port-1 全部悬空未接；进入睡眠前固件将 `CFG1` 设为 `0x00` 并推挽输出高电平以消除浮空漏电）。

| 扩展端口脚 | 信号宏名 | 方向 | 有效电平与硬件职责说明 |
| :---: | :--- | :---: | :--- |
| `P0.0` | `IOE_MODE` | 输出 | 墨水屏栅极驱动模式控制信号（扫描期间置高，睡眠/空闲拉低） |
| `P0.1` | `IOE_XOE` | 输出 | 墨水屏源极输出使能信号（Output Enable） |
| `P0.2` | `IOE_CW_INT` | **输入** | 连接 CW32 PMU 的 `PA01 (CW_INT)` 开漏中断线（低电平表示 PMU 事件 FIFO 非空；主机下电关机前会临时改为输出低，防止关机期间翻转 `INT#`） |
| `P0.3` | `IOE_SY_EN` | 输出 | `SY7636ARMC` 屏幕电源芯片总使能（高电平开启屏电源轨并使能 `0x62` I2C 通信） |
| `P0.4` | `IOE_SY_VCOM_EN` | 输出 | `SY7636ARMC` 的 VCOM 输出控制脚（仅在实际刷屏扫描窗口内拉高，防画面压黑） |
| `P0.5` | `IOE_SY_PGOOD` | **输入** | `SY7636ARMC` 电源轨就绪状态回读（开漏，高电平表示正负高压轨已稳定建立） |
| `P0.6` | `IOE_SD_CD` | **输入** | microSD 卡槽机械检测脚（**低电平 = 已插入 TF 卡**；高电平 = 未插卡） |
| `P0.7` | `IOE_TP_RST` | 输出 | `CST836U` 触控芯片硬件复位脚（低电平复位，高电平释放运行；用于从深睡唤醒触控） |
| `P1.0` ~ `P1.7` | 未连接 (`NC`) | 悬空 | PCB 未引出使用；运行时 `CFG1=0xFF`，休眠时推高节电 |

---

### 6.4 CW32L010F8U6（QFN20）PMU 芯片引脚定义表

| 引脚号 | 芯片端口 | 板级网络名称 | 功能说明 |
| :---: | :--- | :--- | :--- |
| `1` | `PB07 / NRST` | `PMU_NRST` | PMU 硬件复位（生产烧录 ISP 模式控制） |
| `2` | `PA00` | `ESP_EN` | **ESP32-S3 主控供电/使能输出**（高电平开机运行，低电平彻底关断主控） |
| `3` | `PA01` | `CW_INT` | **PMU 事件中断输出**（开漏低有效，连接至 `FCA9555 P0.2`） |
| `4` | `VSS` | `GND` | 电源地 |
| `5` | `VCORE` | `VCORE` | 内核稳压滤波脚（外接 `100~470 nF` 电容到地，严禁外部供电） |
| `6` | `VDD` | `PMU_3V3` | 常供电电源输入（约 `3.3 V`） |
| `7` | `PA02` | `BAT_MEASURE_EN` | 电池分压采样开关使能输出（打开后延时 10 ms 再采样 ADC） |
| `8` | `PB00` | `CHARGE_STATUS` | 连接 `LY4566-420` 充电状态输出脚 |
| `9` | `PB01` | `NC` | 未使用 |
| `10` | `PA03` | `BAT_ADC` | 电池分压电压 ADC 输入（上臂 `33 kΩ` / 下臂 `100 kΩ`，系数 `1.33`） |
| `11` | `PA04` | `ESP_BOOT` | 连接 ESP32-S3 `GPIO0`（进入下载模式时拉低 `500 ms` 配合 `ESP_EN` 复位） |
| `12` | `PA05` | `LED_RED` | 红色状态指示灯 PWM 输出 |
| `13` | `PA06` | `LED_WHITE` | 白色状态指示灯 PWM 输出 |
| `14` | `PA07` | `SWDIO / UART1_RXD` | 生产固件烧录 SWD 数据线 / ISP 接口（出厂已设等级 1 读保护，一次性烧录无 OTA） |
| `15` | `PA08` | `SWCLK / UART1_TXD` | 生产固件烧录 SWD 时钟线 / ISP 接口 |
| `16` | `PB02` | `POWER_KEY` | 侧边物理电源按键输入（低电平有效，30 ms 消抖） |
| `17` ~ `18` | `PB03` / `PB04` | `NC` | 未使用 |
| `19` | `PB05` | `I2C_SDA` | 连接板级共享 I2C 数据线（ESP32 `GPIO39`） |
| `20` | `PB06` | `I2C_SCL` | 连接板级共享 I2C 时钟线（ESP32 `GPIO40`） |

---

## 7. 按键操作与双色 LED 灯光状态矩阵

综合随附说明卡与 PMU v1.0.8 协议手册，整机电源键交互与红/白双色指示灯逻辑（按灯光优先级从高到低及操作场景汇总）如下：

| 所处状态 | 电源按键 / 充电动作 | 硬件与协议行为响应 | 双色 LED 灯光表现（说明卡 vs 底层精确时序） |
| :--- | :--- | :--- | :--- |
| **关机态 (`OFF`)** | **长按 ≥ 1 秒** | 电池 >3050 mV（或充电中）时拉高 `ESP_EN=1` 开机进入 `BOOT_WAIT` | 说明卡：*白色亮起 1 次*<br>底层：主机就绪白闪 250 ms（PMU 冷上电自检为红 150ms→灭→白 150ms） |
| **关机态（低电）** | **长按 ≥ 1 秒**（电池 ≤3050 mV 且未插电） | **拒绝开机**，防止电芯过放损坏 | **红色闪烁 2 次** |
| **PMU 深睡态** | **短按（< 1 秒）** | 唤醒 CW32 PMU（冷启动未关从机时开启 15s I2C 通信窗口），不启动 ESP32 | 无灯光；若处于 **`SOFT_SLEEP` 软睡态**，**短按直接拉高开机** |
| **开机态 (`RUNNING`)** | **按住不放期间** / **短按** | 按下/抬起/短按产生 I2C 事件（`0x01~0x03`）通知 ESP32（官方固件短按触发**锁屏休眠**） | **按住按键期间红灯常亮** |
| **开机态 (`RUNNING`)** | **连续按住满 8 秒** | PMU 仅推送 `0x05 KEY_FORCE_OFF` 事件通知 ESP32 执行落盘与协作关机，**尚不切断电源** | 保持按下红灯（等待继续按满 10s 或主机响应关机） |
| **开机态 (`RUNNING`)** | **连续按住 ≥ 10 秒**（官网指引建议先拔下 USB 线） | **PMU 硬件强制拉低 `ESP_EN=0` 断电关机**（`last_action_reason = 10`） | 说明卡：*红色闪烁 1 次*<br>底层：关机序列 **红闪 150 ms × 4**（复位脉冲为红闪 250 ms × 1） |
| **开机态 (`RUNNING`)** | **短按 2 次（间隔 ≤1.2s）+ 第 3 次长按 ≥ 3 秒**（**先拔下 USB 线**，等灯交替闪烁并熄灭后松手，再接回 USB） | **强制进入 ESP32 ROM 下载（BOOT）模式**：PMU 拉低 `ESP_BOOT=0` 并复位 `ESP_EN`，500 ms 后释放 BOOT 进入烧录态；**退出方法**：先拔线长按 10s 强制关机，再重新开机 | 说明卡：*红色 - 白色 - 红色*<br>底层：0.15s × 7 序列 **`灭-白-灭-红-灭-白-灭`** |
| **任意状态（插电）** | **USB-C 充电进行中**（`CHARGING`） | `LY4566-420` 恒流/恒压充电中（可通过命令 `0x0504=0` 关闭充电灯） | **红色呼吸灯**（周期 `2.6 s`，暗段 `0.3 s`） |
| **任意状态（插电）** | **电池已充满**（`FULL_INFERRED`） | 充电器在位且 3 秒内状态脚无边沿跳变判定充满 | **白色常亮**（`BOOT_WAIT` 阶段除外） |

---

## 8. 固件烧录、调试与硬件保护红线

### 8.0 官方演示系统功能模块与开源许可

根据官方 `docs/read_0/demo_firmware` 与 `firmware/docs/CHANGELOG.md`（最近更新至 `2026-10-09`）：

- **基本操作**：功能菜单按页展示演示，`KEY1` 与 `KEY3` 用于菜单翻页，`KEY2` 执行整屏 GC16 强刷清残影；锁屏默认走关机（`EN=0`），空闲 2 分钟自动锁屏（传书页不计时）。
- **11 项官方演示模块**：`概览`、`墨水屏刷新`（GC16 / DU / 16 灰阶 / 快速 8 灰阶及耗时）、`阅读测试`（支持 UTF-8/GBK TXT 与 EPUB 文本及 JPEG/PNG 插图点击预览，64 px 手势翻页）、`触摸`、`加速度计与诊断`、`电源与电池`、`电源管理协议与电源按键`、`睡眠与唤醒`、`TF 卡与蜂鸣器`（*注意格式化会清除卡内数据*）、`字体`（支持 Wi-Fi 上传 ≤32 MiB 完整 TTF）、`扩展口与设备功能自检`。
- **仓库开源许可细分**：
  - 固件主体代码：**Apache-2.0**
  - 墨水屏驱动 `components/epdiy`（基于 `epdiy v2.0.0` 裁剪）：**LGPL-3.0-or-later**
  - 内置字体 `ChillDuanSans VF v1.30`（内嵌子集命名 `Read Pico UI`）：**SIL OFL-1.1**

### 8.1 编译、Web Serial 刷机与调试核心要点

1. **工具链版本要求**：官方明确要求使用 **ESP-IDF `v6.1`**（`read_pico_flash_hpm.c` 依赖 v6 新增的 `esp_flash_chips/spi_flash_override.h`；不可使用 v5.x，也不可使用 `espressif/idf:latest` master 快照，否则会在 `lcd_driver.c` 报时钟参数类型不匹配并改写 `dependencies.lock`）。
   - **本地 ESP-IDF `v6.0.1` 实测兼容备注**：若本机工具链为 `v6.0.1`，使用官方 `sdkconfig.defaults` 中的 `CONFIG_SPI_FLASH_HPM_DC_DISABLE=y` 会触发 `spi_flash_hpm_enable.c:388` 的 `spi_flash_hpm_probe_chip_with_dummy_bit3_4` 未定义编译错误；可在 `sdkconfig.defaults` 中改为 `CONFIG_BOOTLOADER_FLASH_DC_AWARE=y` + `CONFIG_SPI_FLASH_HPM_DC_AUTO=y` 通过编译（`read_pico_flash_hpm.c` 强覆盖仍使 `ZB25VQ128` 走 SR3-bit5 HPM，并在真机 `COM6` 实测启动正常）。
2. **Web Serial 网页刷机规范（面向第三方固件体验）**：
   - 必须使用**桌面版 Chrome 或 Edge** 浏览器（手机浏览器和微信内置浏览器不支持 Web Serial）；
   - **首次安装或跨不同第三方系统切换时，必须使用完整安装方式（从 `0x0` 写入全量包）**。应用升级包、TF 卡升级与 OTA 均要求分区布局兼容，切勿替代完整安装，也勿混用不同系统的引导程序、分区表、应用与语言/字库资源（例如 CPYOS 0.1.0/0.1.1 升至 0.1.2 需同步更新数据分区）；
   - 刷机前请先备份书籍、笔记、阅读记录与设置；刷写未完成前切勿拔线或强制重启；官方产品页（`https://dot.mindreset.tech/product/read`）已内置 8 款常用系统的“即刻安装”入口。
3. **USB-C 免按键直连烧录**：
   - 将开发板通过具备数据传输能力的 USB-C 线连接电脑，识别为 **`VID_303A & PID_1001`（USB JTAG/serial debug unit，Windows 下显示为 `COMx`）**。
   - 标准烧录命令（在 `build/` 目录下使用 `@flash_args` 三段归位，Windows PowerShell 中 `@flash_args` 必须加单引号）：
     ```powershell
     # ESP-IDF 一键编译烧录监视
     idf.py set-target esp32s3
     idf.py build
     idf.py -p COMx flash monitor

     # 或脱离 idf.py 仅使用 esptool 烧录编译产物（位于 build 目录内）
     python -m esptool --chip esp32s3 -p COMx -b 460800 --before default-reset --after hard-reset write-flash '@flash_args'
     ```
   - **端口命名注意**：Windows 下 `esptool` v5.x 必须传 `COMx`，**切勿传 `\\.\COMx`**（否则会报 `Failed to get VID/PID` 与 `Write timeout`）。
   - **唤醒后电脑不识别 USB 排障顺序**：① 更换标准 USB-A 转 USB-C 数据线 → ② 对设备执行一次睡眠再唤醒 → ③ 重启开发板或用“短按×2 + 长按 3s”进入下载模式。

### 8.2 严禁触碰的硬件与底层安全红线

> **警告**：小纸 Pico 为高度开放的专业硬件开发工具，编写自定义固件或移植第三方系统（如 CrossMux、EDC Book、kiikoread、Treader 等）时，**必须遵守以下硬件保护约束**，否则可能损坏屏幕、烧毁蜂鸣器或导致系统循环崩溃：

1. **严禁将独立 App 镜像直接烧写到 `0x0` 地址**：应用固件 `Read_Pico.bin` 起始偏移为 **`0x10000`**（`0x0` 为 Bootloader，`0x8000` 为分区表）。误写 `0x0` 会覆盖引导区导致变砖不启动（墨水屏因断电保持旧画面易产生“没坏”的错觉，需用 `@flash_args` 全量重刷恢复）。
2. **严禁手工篡改墨水屏驱动波形表（`waveforms/*.h`）或长时间常开 `VCOM_EN`**：篡改面板驱动波形会导致丧失官方保修并可能永久损伤电子纸微胶囊极化特性；保轨空闲期必须关断 `VCOM_EN`。
3. **严禁覆写 `SY7636A` 的高压配置寄存器与 PMU 内的出厂 VCOM 值**：`SY7636A` 的 VLDO、放电、上电延时等寄存器保持硬件默认只读；面板专属 VCOM 已在出厂时逐机光学标定并写入 PMU `0xFE00` 维护页，切勿随意调用 `0x0511 (VCOM_SET)` 覆盖。
4. **严禁开启 ESP-IDF 的 `SPIRAM_TIMING_TUNING_POINT_VIA_TEMPERATURE_SENSOR`**：ESP-IDF 的 120 MHz MSPI 温度动态调优仅验证了 `0xC8 / 0x20` 厂商 Flash，本板搭载 Zbit `0x5E4018`，一旦开启该宏会导致系统在 `do_system_init_fn` 触发 `"flash model has not been verified"` 断言并无限重启。
5. **严禁蜂鸣器 `GPIO2` 在空闲态输出高电平或 50% PWM 占空比**：`Q1 (AO3400A)` 为直驱低边开关，无隔直电容，非发声期间必须将 `GPIO2` 拉低关断。

---

## 9. 官方使用维护、环保合规与保外维修价目

### 9.1 日常使用与维护注意事项

根据官方产品文档 `docs/read_0/index.mdx`：

- 屏幕为玻璃制品，请注意防摔与防挤压保护；
- 清洁产品时避免进水，机身与屏幕表面脏污可用软布蘸中性洗涤剂轻拭；
- 远离高温、高湿、超低温等恶劣环境；
- 不可将产品浸没在水中。

### 9.2 有害物质限制说明（SJ/T 11364—2024）

小纸 Pico（`RDP-G01-W`）在正常使用条件下的**环保使用期限为 10 年**（环保使用期限不等同于产品安全使用期限或质量保证期限）：

| 部件名称 | 铅 (Pb) | 汞 (Hg) | 镉 (Cd) | 六价铬 [Cr(VI)] | PBB | PBDE | DBP | DIBP | BBP | DEHP |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| 印刷电路板组件及电子元器件 | × | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ |
| 显示屏 | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ |
| 电池组 | × | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ |
| 外壳 | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ |
| 其他部件 | ○ | ○ | ○ | ○ | ○ | ○ | ○ | ○ | × | ○ |

> `○` 表示均质材料含量符合 GB/T 26572 限量要求；`×` 表示至少某一均质材料超出限量要求。产品废弃后请交由有资质的回收机构处理。

### 9.3 官方保外维修服务参考价目

依据官方 `docs/read_0/repair_pricing`（适用于过保设备，或保修期内人为损坏设备；保修期内非人为损坏不适用）：

- **报修流程**：联系购买渠道登记维修 → 寄修前 MindReset 按检测结果确认项目与费用 → **基础检测与基础工时费当前免收**。

| 维修项目 | 服务参考价 | 补充说明 |
| :--- | :---: | :--- |
| **主板维修** | `125 元` | — |
| **屏幕与中框维修** | `239 元` | 屏幕、中框任意一项或两项损坏，均按此价收费，不叠加 |
| **更换电池** | `49 元` | 2050 mAh LCO 可更换电池组 |
| **整机单次维修上限** | `239 元` | 同一台小纸 Pico 在一次维修服务中的封顶费用 |

---

## 10. 官方本地资料库与社区系统生态

### 10.1 本地已保存的官方资料索引

- **本地文档总索引**：[docs/README.md](../README.md)
- **小纸 Pico 官方在线文档**：<https://dot.mindreset.tech/docs/read_0>（本地已保存完整中文 MDX 原文）：
  - 产品主页与规格：[index.mdx](../02_official_mirror/read_0/index.mdx)
  - 基本操作与刷机指引：[start/index.mdx](../02_official_mirror/read_0/start/index.mdx)
  - 官方演示系统说明：[demo_firmware.mdx](../02_official_mirror/read_0/demo_firmware.mdx)
  - DIY 编译与刷写指南：[firmware.mdx](../02_official_mirror/read_0/firmware.mdx)
  - 第三方系统安装 FAQ：[faq/firmware_install.mdx](../02_official_mirror/read_0/faq/firmware_install.mdx)
  - 保外维修服务说明：[repair_pricing.mdx](../02_official_mirror/read_0/repair_pricing.mdx)
- **官方演示固件与板级驱动仓库**：<https://github.com/MindReset/read_pico_firmware>（本地：`6a247cc`）
  - 中文总览：[firmware/README.zh-CN.md](../../firmware/README.zh-CN.md)
  - 变更日志与开发者上手手册：[CHANGELOG.md](../../firmware/docs/CHANGELOG.md) / [ONBOARDING.md](../../firmware/docs/ONBOARDING.md)
  - CW32L010 PMU 协议完整资料：[llms-full_zh_cn.md](../../firmware/components/read_pico_pmu/docs/llms-full_zh_cn.md) / [pmu_protocol_zh_cn.h](../../firmware/components/read_pico_pmu/docs/pmu_protocol_zh_cn.h) / [pmu_registers_zh_cn.json](../../firmware/components/read_pico_pmu/docs/pmu_registers_zh_cn.json) / [read_pico_pmu_datasheet_v1.0.8_zh_cn.pdf](../../firmware/components/read_pico_pmu/docs/read_pico_pmu_datasheet_v1.0.8_zh_cn.pdf)
- **Dot 开放硬件资料仓库**：<https://github.com/MindReset/dot_open_platform>（本地：`64cf59e`）
  - 小纸 Pico 硬件与外壳说明：[devices/read_0/README.md](../../dot_open_platform/devices/read_0/README.md) / [manifest.json](../../dot_open_platform/devices/read_0/manifest.json)
  - 外壳 3D 模型文件：[read_0-enclosure.step](../../dot_open_platform/devices/read_0/enclosure/step/read_0-enclosure.step)（[enclosure/README.md](../../dot_open_platform/devices/read_0/enclosure/README.md)）
- **其他官方配套仓库**：`MindReset/dot_web_docs`（文档站源码，本地同步自 `f9d0746`）、`MindReset/dot_assistant`（AI 助手与 Skills/OpenAPI）。

### 10.2 官方文档收录的 27 款社区第三方系统生态（`docs/read_0/start/*`）

> 全部系统的完整安装步骤、目录规范、快捷键与更新日志原文均已保存在本地 [docs/02_official_mirror/read_0/start/](../02_official_mirror/read_0/start/meta.json) 目录。官方产品页亦提供 8 款系统的集成安装入口：<https://dot.mindreset.tech/product/read>

| 定位分类 | 系统名称 | 核心特性与源码 / 官网入口 | 本地文档 |
| :--- | :--- | :--- | :--- |
| **综合阅读主力** | **CrossMux** | 基于 CrossPoint，中文排版、EPUB 查词/摘录、Calibre 传书（`github.com/0x1abin/crossmux`） | [crossmux.mdx](../02_official_mirror/read_0/start/crossmux.mdx) |
| **综合阅读主力** | **kiikoread** | EPUB/TXT、蓝牙翻页器、三键自定义、Wi-Fi/USB 传书与 OTA（`github.com/wegooo-cell/read-pico-reader`） | [kiikoread.mdx](../02_official_mirror/read_0/start/kiikoread.mdx) |
| **综合阅读主力** | **RickyOS** | 基于 CrossMux，Markdown、竖排古籍、阅读统计与多样锁屏（`github.com/chinoryunqin/RickyOS`，1.2+ 闭源免费） | [rickyos.mdx](../02_official_mirror/read_0/start/rickyos.mdx) |
| **综合阅读主力** | **WhiteOS** | 本地 EPUB/PDF/TXT、非官方微信读书、Anki `.apkg` 离线复习（`github.com/446599/whiteos`） | [whiteos.mdx](../02_official_mirror/read_0/start/whiteos.mdx) |
| **阅读 / 查词 / 网文** | **Pico Page** | 开源轻量、StarDict 长按查词、KOReader 进度同步（`github.com/eMUQI/pico-page`） | [pico_page.mdx](../02_official_mirror/read_0/start/pico_page.mdx) |
| **阅读 / 查词 / 网文** | **if-ink OS** | 基于 kiikoread、Markdown 表格、坚果云 WebDAV、离线查词（`github.com/yiifanrecyclable/if-ink-OS`） | [if_ink_os.mdx](../02_official_mirror/read_0/start/if_ink_os.mdx) |
| **阅读 / 查词 / 网文** | **ThingsOS** | 本地阅读 + 非官方微信读书划线书评、阅读热力图（`github.com/flowflic/ThingsOS`） | [thingsos.mdx](../02_official_mirror/read_0/start/thingsos.mdx) |
| **阅读 / 查词 / 网文** | **脆皮鸭 CPYOS** | 本地多格式、晋江文学城、微信读书离线、离线拼音输入（`github.com/Yana-Hangabina/cpyos`） | [cpyos.mdx](../02_official_mirror/read_0/start/cpyos.mdx) |
| **阅读 / 查词 / 网文** | **Glint（微光）** | 微信读书扫码离线与时长回传、本地 EPUB/TXT（`github.com/xiixiixixi/glint-reader`） | [glint.mdx](../02_official_mirror/read_0/start/glint.mdx) |
| **阅读 / 笔记 / 桌面** | **研读 YanReader** | 阅读 + 写作（Flomo/WebDAV/DeepSeek）+ GTD、支持 BLE 键盘（`github.com/autumnc/YanReader-pico`） | [yanreader.mdx](../02_official_mirror/read_0/start/yanreader.mdx) |
| **阅读 / 笔记 / 桌面** | **Take Easy** | 阅读 + 天气/黄历/番茄钟/便签 + 全拼/九宫格输入法（`github.com/takeeasy-cui/take-easy`） | [take_easy.mdx](../02_official_mirror/read_0/start/take_easy.mdx) |
| **阅读 / 笔记 / 桌面** | **TreaderOS** | 开放 `.tpk` JS 应用生态、漫画/待办/文件管理、可选 NAS/Android 宿主（`github.com/bidabrain/treaderos`） | [treaderos.mdx](../02_official_mirror/read_0/start/treaderos.mdx) |
| **纯桌面效率看板** | **MatteDay** | 不读电子书，专注 14 天 CalDAV 日程、Todoist/滴答同步、RSS 与桌面状态牌（`matteday.com/zh`） | [matteday.mdx](../02_official_mirror/read_0/start/matteday.mdx) |
| **其他阅读/卡片系统** | **其余 14 款系统** | **CrossLink Pixel / 2.0**（[1](../02_official_mirror/read_0/start/crosslink.mdx)/[2](../02_official_mirror/read_0/start/crosslink_2.mdx)）、**Just Read**（[link](../02_official_mirror/read_0/start/justread.mdx)）、**AuraReader**（[link](../02_official_mirror/read_0/start/aurareader.mdx)）、**PageRest**（[link](../02_official_mirror/read_0/start/pagerest.mdx)）、**VanOS**（[link](../02_official_mirror/read_0/start/vanos.mdx)）、**Folio Book**（[link](../02_official_mirror/read_0/start/folio_book.mdx)）、**XH View OS**（[link](../02_official_mirror/read_0/start/xh_view_os.mdx)）、**页间 Folio**（[link](../02_official_mirror/read_0/start/folio.mdx)）、**Lumi**（[link](../02_official_mirror/read_0/start/lumi.mdx)）、**EDC Book**（[link](../02_official_mirror/read_0/start/edc_book.mdx)）、**墨阅书匣**（[link](../02_official_mirror/read_0/start/moyue_bookbox.mdx)）、**BrightOS**（[link](../02_official_mirror/read_0/start/brightos.mdx)）、**Mayos**（[link](../02_official_mirror/read_0/start/mayos.mdx)） | `docs/02_official_mirror/read_0/start/` |
