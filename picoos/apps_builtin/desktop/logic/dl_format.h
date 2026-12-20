/*
 * Value texts of the system status, card and network pages (M2.2 spec §4, §5).
 * Pure logic, host-tested. Inputs are plain numbers so this does not depend on
 * pos_services.h; the pages map the PosSysInfo / PosCardDetail / PosNetStatus
 * fields onto these.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Sizes ---- */

/// "182 KB" (KiB, rounded).
void dl_fmt_kib(char* out, size_t size, uint64_t bytes);
/// "5.1 MB" (MiB, one decimal).
void dl_fmt_mib1(char* out, size_t size, uint64_t bytes);
/// "16 MB" (MiB, rounded to a whole number).
void dl_fmt_mib0(char* out, size_t size, uint64_t bytes);
/// Any size: "512 B", "6.8 KB" (one decimal below 10), "36 KB", "1.2 MB", "59.6 GB".
void dl_fmt_size(char* out, size_t size, uint64_t bytes);

/* ---- System status ---- */

/// "15 分", "2 小时 13 分", "1 天 3 小时".
void dl_fmt_uptime(char* out, size_t size, uint32_t sec);
/// esp_reset_reason_t: "上电", "软件重启", "崩溃后重启", "看门狗", "烧录后复位",
/// "唤醒", else "其它（n）".
void dl_fmt_reset_reason(char* out, size_t size, int reason);
/// "Dec 15 2026 20:30" (or "Dec 15 2026 20:30:12") -> "2026-12-15 20:30"; anything
/// else is copied unchanged.
void dl_fmt_build(char* out, size_t size, const char* build);
/// "核 0 12% · 核 1 3%"; one core "核 0 12%"; "—" before the second sample.
void dl_fmt_cpu_load(char* out, size_t size, bool valid, int cores, int load0, int load1);
/// "可用 182 KB / 共 320 KB" (KB) or "可用 5.1 MB / 共 8.0 MB" (`mib`).
void dl_fmt_free_total(char* out, size_t size, uint64_t free_bytes, uint64_t total_bytes, bool mib);
/// "已用 64 KB / 3.0 MB", or "空闲 / 3.0 MB" when no app runs.
void dl_fmt_app_heap(char* out, size_t size, bool running, uint64_t used, uint64_t total);
/// "1.47 MB / 分区 4.0 MB".
void dl_fmt_firmware(char* out, size_t size, uint64_t bytes, uint64_t partition);
/// "ESP32-S3 v0.2".
void dl_fmt_chip(char* out, size_t size, const char* model, int rev_major, int rev_minor);
/// "双核 240 MHz" / "单核 160 MHz".
void dl_fmt_cpu(char* out, size_t size, int cores, int mhz);
/// "84:C7:BB:5F:71:A4".
void dl_fmt_mac(char* out, size_t size, const uint8_t mac[6]);
/// "1540 mV（出厂值，只读）" or "1290 mV（默认值，只读）".
void dl_fmt_vcom(char* out, size_t size, int mv, bool from_pmu);
/// "1234 次".
void dl_fmt_times(char* out, size_t size, uint32_t n);
/// "3.95 V · 87%", "—" when not valid.
void dl_fmt_battery(char* out, size_t size, bool valid, int mv, int permille);
/// "已充满" / "充电中" / "未充电".
const char* dl_fmt_charge(bool charging, bool full);
/// "CW32 固件 1.1.0".
void dl_fmt_pmu(char* out, size_t size, const uint8_t fw[3]);
/// "32.1 °C", "-5.3 °C".
void dl_fmt_temp(char* out, size_t size, int centi);
/// "无" or "0x00000004".
void dl_fmt_faults(char* out, size_t size, uint32_t faults);
/// "CST836U 正常" / "CST836U 未就绪".
void dl_fmt_device(char* out, size_t size, const char* name, bool ok);
/// "5 / 5 在线".
void dl_fmt_i2c(char* out, size_t size, int online, int total);
/// "正常 · 已封锁 · 拦截 0 次" (or "未封锁"); "未通过" when the gate failed.
void dl_fmt_guard(char* out, size_t size, bool ok, bool sealed, uint32_t denied);

/* ---- TF card ---- */

/// "已挂载" / "未插卡" / "需 FAT32 格式" / "无法读取" (DlCardState order).
const char* dl_fmt_card_status(int card_state);
/// "FAT32 · 簇 32 KB"; "未知" for type 0.
void dl_fmt_fs(char* out, size_t size, int fat_type, uint32_t cluster_bytes);
/// "5 个 · 36 KB".
void dl_fmt_card_apps(char* out, size_t size, uint32_t count, uint64_t bytes);
/// Filled width of the usage bar's inner width.
int dl_usage_fill(uint64_t used, uint64_t total, int inner_w);
/// "未测试" / "测试中…" / "写 3.2 MB/s · 读 8.5 MB/s" / "测试失败".
void dl_fmt_speed(char* out, size_t size, bool running, bool done, bool ok, uint32_t write_kib_s,
                  uint32_t read_kib_s);

/* ---- Network ---- */

/// Same order as PosNetResult.
typedef enum {
    DlNetResultNone = 0,
    DlNetResultOk,
    DlNetResultNoConfig,
    DlNetResultNotFound,
    DlNetResultAuthFailed,
    DlNetResultNoIp,
    DlNetResultNtpTimeout,
    DlNetResultCancelled,
    DlNetResultStorage,
    DlNetResultError,
} DlNetResult;

typedef enum {
    DlSignalWeak = 0,
    DlSignalMedium,
    DlSignalStrong,
} DlSignal;

/// >= -60 dBm strong, >= -75 medium, else weak.
DlSignal dl_signal_level(int rssi);
/// Bars drawn filled for a level: strong 4, medium 3, weak 2.
int dl_signal_bars(DlSignal level);
/// "信号 强 · 加密" / "信号 弱 · 开放".
void dl_fmt_ap_detail(char* out, size_t size, int rssi, bool secured);
/// Network page "状态": "空闲" / "扫描中…" / "连接中…" / "对时中…" / "不可用".
const char* dl_fmt_net_activity(bool available, int activity);
/// Network settings "状态": "不可用" / "扫描中…" / "正在连接…" / "同步中…" / "已连接" / "未连接".
const char* dl_fmt_net_conn_state(bool available, bool connected, int activity);
/// Short reason: "成功", "未设置网络", "找不到这个网络", "密码错误", "拿不到网络地址",
/// "对时超时", "已中断", "无法保存设置", "连接超时".
const char* dl_fmt_net_result(DlNetResult result);
/// Network page "上次对时": "从未"; "12-15 20:41 · 成功"; after a failure
/// "失败 · 密码错误" (with the time of the last good sync in front when there is one).
void dl_fmt_last_sync(char* out, size_t size, bool ever_synced, uint32_t last_sync_local, DlNetResult last);
/// "+3 秒", "-12 秒", "0 秒"; "—" before the first sync.
void dl_fmt_offset(char* out, size_t size, bool ever_synced, int32_t offset_sec);
/// Password page error line after a failed connect: "密码错误", "找不到这个网络",
/// "拿不到网络地址", else "连接超时".
const char* dl_pass_error(DlNetResult result);

#ifdef __cplusplus
}
#endif
