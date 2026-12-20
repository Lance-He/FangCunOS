/*
 * Value texts, see dl_format.h.
 */
#include "dl_format.h"

#include <stdio.h>
#include <string.h>

#include "desktop_logic.h"
#include "dl_time.h"

#define KIB 1024ull
#define MIB (1024ull * 1024ull)
#define GIB (1024ull * 1024ull * 1024ull)

static unsigned long long tenths(uint64_t bytes, uint64_t unit) {
    return (unsigned long long)((bytes * 10u + unit / 2u) / unit);
}

/* ---- Sizes ---- */

void dl_fmt_kib(char* out, size_t size, uint64_t bytes) {
    snprintf(out, size, "%llu KB", (unsigned long long)((bytes + KIB / 2u) / KIB));
}

void dl_fmt_mib1(char* out, size_t size, uint64_t bytes) {
    const unsigned long long t = tenths(bytes, MIB);
    snprintf(out, size, "%llu.%llu MB", t / 10u, t % 10u);
}

void dl_fmt_mib0(char* out, size_t size, uint64_t bytes) {
    snprintf(out, size, "%llu MB", (unsigned long long)((bytes + MIB / 2u) / MIB));
}

void dl_fmt_size(char* out, size_t size, uint64_t bytes) {
    if (bytes < KIB) {
        snprintf(out, size, "%llu B", (unsigned long long)bytes);
        return;
    }
    unsigned long long t = tenths(bytes, KIB);
    if (t < 10240u) {
        if (t < 100u) {
            snprintf(out, size, "%llu.%llu KB", t / 10u, t % 10u);
        } else {
            snprintf(out, size, "%llu KB", (t + 5u) / 10u);
        }
        return;
    }
    t = tenths(bytes, MIB);
    if (t < 10240u) {
        snprintf(out, size, "%llu.%llu MB", t / 10u, t % 10u);
        return;
    }
    t = tenths(bytes, GIB);
    snprintf(out, size, "%llu.%llu GB", t / 10u, t % 10u);
}

/* ---- System status ---- */

void dl_fmt_uptime(char* out, size_t size, uint32_t sec) {
    const uint32_t min = sec / 60u;
    if (min < 60u) {
        snprintf(out, size, "%lu 分", (unsigned long)min);
    } else if (min < 24u * 60u) {
        snprintf(out, size, "%lu 小时 %lu 分", (unsigned long)(min / 60u), (unsigned long)(min % 60u));
    } else {
        snprintf(out, size, "%lu 天 %lu 小时", (unsigned long)(min / 1440u), (unsigned long)(min % 1440u / 60u));
    }
}

void dl_fmt_reset_reason(char* out, size_t size, int reason) {
    // esp_reset_reason_t (ESP-IDF v6.1): 1 power-on, 3 sw, 4 panic, 5..7 watchdogs,
    // 8 deep-sleep wake, 11 USB, 12 JTAG.
    const char* text = NULL;
    switch (reason) {
    case 1: text = "上电"; break;
    case 3: text = "软件重启"; break;
    case 4: text = "崩溃后重启"; break;
    case 5:
    case 6:
    case 7: text = "看门狗"; break;
    case 8: text = "唤醒"; break;
    case 11:
    case 12: text = "烧录后复位"; break;
    default: break;
    }
    if (text != NULL) {
        snprintf(out, size, "%s", text);
    } else {
        snprintf(out, size, "其它（%d）", reason);
    }
}

void dl_fmt_build(char* out, size_t size, const char* build) {
    static const char k_months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = "";
    int day = 0, year = 0, hour = 0, minute = 0;
    if (build != NULL && sscanf(build, "%3s %d %d %d:%d", mon, &day, &year, &hour, &minute) == 5 &&
        strlen(mon) == 3) {
        const char* p = strstr(k_months, mon);
        if (p != NULL && (p - k_months) % 3 == 0 && day >= 1 && day <= 31 && year >= 2000 && year <= 2999 &&
            hour >= 0 && hour < 24 && minute >= 0 && minute < 60) {
            snprintf(out, size, "%04d-%02d-%02d %02d:%02d", year, (int)(p - k_months) / 3 + 1, day, hour, minute);
            return;
        }
    }
    snprintf(out, size, "%s", build != NULL ? build : "");
}

void dl_fmt_cpu_load(char* out, size_t size, bool valid, int cores, int load0, int load1) {
    if (!valid) {
        snprintf(out, size, "—");
    } else if (cores < 2) {
        snprintf(out, size, "核 0 %d%%", load0);
    } else {
        snprintf(out, size, "核 0 %d%% · 核 1 %d%%", load0, load1);
    }
}

void dl_fmt_free_total(char* out, size_t size, uint64_t free_bytes, uint64_t total_bytes, bool mib) {
    char f[32];
    char t[32];
    if (mib) {
        dl_fmt_mib1(f, sizeof f, free_bytes);
        dl_fmt_mib1(t, sizeof t, total_bytes);
    } else {
        dl_fmt_kib(f, sizeof f, free_bytes);
        dl_fmt_kib(t, sizeof t, total_bytes);
    }
    snprintf(out, size, "可用 %s / 共 %s", f, t);
}

void dl_fmt_app_heap(char* out, size_t size, bool running, uint64_t used, uint64_t total) {
    char t[32];
    dl_fmt_mib1(t, sizeof t, total);
    if (!running) {
        snprintf(out, size, "空闲 / %s", t);
        return;
    }
    char u[32];
    dl_fmt_size(u, sizeof u, used);
    snprintf(out, size, "已用 %s / %s", u, t);
}

void dl_fmt_firmware(char* out, size_t size, uint64_t bytes, uint64_t partition) {
    const unsigned long long h = (unsigned long long)((bytes * 100u + MIB / 2u) / MIB);
    char p[32];
    dl_fmt_mib1(p, sizeof p, partition);
    snprintf(out, size, "%llu.%02llu MB / 分区 %s", h / 100u, h % 100u, p);
}

void dl_fmt_chip(char* out, size_t size, const char* model, int rev_major, int rev_minor) {
    snprintf(out, size, "%s v%d.%d", model != NULL ? model : "?", rev_major, rev_minor);
}

void dl_fmt_cpu(char* out, size_t size, int cores, int mhz) {
    snprintf(out, size, "%s %d MHz", cores >= 2 ? "双核" : "单核", mhz);
}

void dl_fmt_mac(char* out, size_t size, const uint8_t mac[6]) {
    snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void dl_fmt_vcom(char* out, size_t size, int mv, bool from_pmu) {
    snprintf(out, size, "%d mV（%s，只读）", mv, from_pmu ? "出厂值" : "默认值");
}

void dl_fmt_times(char* out, size_t size, uint32_t n) {
    snprintf(out, size, "%lu 次", (unsigned long)n);
}

void dl_fmt_battery(char* out, size_t size, bool valid, int mv, int permille) {
    if (!valid) {
        snprintf(out, size, "—");
        return;
    }
    if (mv < 0) mv = 0;
    if (permille < 0) permille = 0;
    if (permille > 1000) permille = 1000;
    const int centi_v = (mv + 5) / 10;
    snprintf(out, size, "%d.%02d V · %d%%", centi_v / 100, centi_v % 100, (permille + 5) / 10);
}

const char* dl_fmt_charge(bool charging, bool full) {
    return full ? "已充满" : charging ? "充电中" : "未充电";
}

void dl_fmt_pmu(char* out, size_t size, const uint8_t fw[3]) {
    snprintf(out, size, "CW32 固件 %d.%d.%d", fw[0], fw[1], fw[2]);
}

void dl_fmt_temp(char* out, size_t size, int centi) {
    const int neg = centi < 0;
    const int a = neg ? -centi : centi;
    const int tenth = (a + 5) / 10;   // rounded to 0.1
    snprintf(out, size, "%s%d.%d °C", neg && tenth != 0 ? "-" : "", tenth / 10, tenth % 10);
}

void dl_fmt_faults(char* out, size_t size, uint32_t faults) {
    if (faults == 0) {
        snprintf(out, size, "无");
    } else {
        snprintf(out, size, "0x%08lX", (unsigned long)faults);
    }
}

void dl_fmt_device(char* out, size_t size, const char* name, bool ok) {
    snprintf(out, size, "%s %s", name, ok ? "正常" : "未就绪");
}

void dl_fmt_i2c(char* out, size_t size, int online, int total) {
    snprintf(out, size, "%d / %d 在线", online, total);
}

void dl_fmt_guard(char* out, size_t size, bool ok, bool sealed, uint32_t denied) {
    if (!ok) {
        snprintf(out, size, "未通过");
        return;
    }
    snprintf(out, size, "正常 · %s · 拦截 %lu 次", sealed ? "已封锁" : "未封锁", (unsigned long)denied);
}

/* ---- TF card ---- */

const char* dl_fmt_card_status(int card_state) {
    switch (card_state) {
    case DlCardOk: return "已挂载";
    case DlCardBadFormat: return "需 FAT32 格式";
    case DlCardError: return "无法读取";
    case DlCardNone:
    default: return "未插卡";
    }
}

void dl_fmt_fs(char* out, size_t size, int fat_type, uint32_t cluster_bytes) {
    if (fat_type != 12 && fat_type != 16 && fat_type != 32) {
        snprintf(out, size, "未知");
        return;
    }
    char c[32];
    dl_fmt_size(c, sizeof c, cluster_bytes);
    snprintf(out, size, "FAT%d · 簇 %s", fat_type, c);
}

void dl_fmt_card_apps(char* out, size_t size, uint32_t count, uint64_t bytes) {
    char b[32];
    dl_fmt_size(b, sizeof b, bytes);
    snprintf(out, size, "%lu 个 · %s", (unsigned long)count, b);
}

int dl_usage_fill(uint64_t used, uint64_t total, int inner_w) {
    if (total == 0 || inner_w <= 0) return 0;
    if (used >= total) return inner_w;
    return (int)((used * (uint64_t)inner_w + total / 2u) / total);
}

void dl_fmt_speed(char* out, size_t size, bool running, bool done, bool ok, uint32_t write_kib_s,
                  uint32_t read_kib_s) {
    if (running) {
        snprintf(out, size, "测试中…");
    } else if (!done) {
        snprintf(out, size, "未测试");
    } else if (!ok) {
        snprintf(out, size, "测试失败");
    } else {
        const unsigned long w = ((unsigned long)write_kib_s * 10u + 512u) / 1024u;
        const unsigned long r = ((unsigned long)read_kib_s * 10u + 512u) / 1024u;
        snprintf(out, size, "写 %lu.%lu MB/s · 读 %lu.%lu MB/s", w / 10u, w % 10u, r / 10u, r % 10u);
    }
}

/* ---- Network ---- */

DlSignal dl_signal_level(int rssi) {
    if (rssi >= -60) return DlSignalStrong;
    if (rssi >= -75) return DlSignalMedium;
    return DlSignalWeak;
}

int dl_signal_bars(DlSignal level) {
    switch (level) {
    case DlSignalStrong: return 4;
    case DlSignalMedium: return 3;
    case DlSignalWeak:
    default: return 2;
    }
}

void dl_fmt_ap_detail(char* out, size_t size, int rssi, bool secured) {
    static const char* const k_level[3] = { "弱", "中", "强" };
    snprintf(out, size, "信号 %s · %s", k_level[dl_signal_level(rssi)], secured ? "加密" : "开放");
}

const char* dl_fmt_net_activity(bool available, int activity) {
    if (!available) return "不可用";
    switch (activity) {
    case DlNetScanning: return "扫描中…";
    case DlNetConnecting: return "连接中…";
    case DlNetSyncing: return "对时中…";
    case DlNetIdle:
    default: return "空闲";
    }
}

const char* dl_fmt_net_conn_state(bool available, bool connected, int activity) {
    if (!available) return "不可用";
    switch (activity) {
    case DlNetScanning: return "扫描中…";
    case DlNetConnecting: return "正在连接…";
    case DlNetSyncing: return "同步中…";
    case DlNetIdle:
    default: return connected ? "已连接" : "未连接";
    }
}

const char* dl_fmt_net_result(DlNetResult result) {
    switch (result) {
    case DlNetResultOk: return "成功";
    case DlNetResultNoConfig: return "未设置网络";
    case DlNetResultNotFound: return "找不到这个网络";
    case DlNetResultAuthFailed: return "密码错误";
    case DlNetResultNoIp: return "拿不到网络地址";
    case DlNetResultNtpTimeout: return "对时超时";
    case DlNetResultCancelled: return "已中断";
    case DlNetResultStorage: return "无法保存设置";
    case DlNetResultError: return "连接超时";
    case DlNetResultNone:
    default: return "—";
    }
}

void dl_fmt_last_sync(char* out, size_t size, bool ever_synced, uint32_t last_sync_local, DlNetResult last) {
    if (!ever_synced) {
        if (last == DlNetResultNone || last == DlNetResultOk) {
            snprintf(out, size, "从未");
        } else {
            snprintf(out, size, "失败 · %s", dl_fmt_net_result(last));
        }
        return;
    }
    char when[48];
    dl_format_datetime_short(when, sizeof when, last_sync_local);
    const DlNetResult shown = last == DlNetResultNone ? DlNetResultOk : last;
    snprintf(out, size, "%s · %s", when, dl_fmt_net_result(shown));
}

void dl_fmt_offset(char* out, size_t size, bool ever_synced, int32_t offset_sec) {
    if (!ever_synced) {
        snprintf(out, size, "—");
    } else if (offset_sec > 0) {
        snprintf(out, size, "+%ld 秒", (long)offset_sec);
    } else {
        snprintf(out, size, "%ld 秒", (long)offset_sec);
    }
}

const char* dl_pass_error(DlNetResult result) {
    switch (result) {
    case DlNetResultAuthFailed: return "密码错误";
    case DlNetResultNotFound: return "找不到这个网络";
    case DlNetResultNoIp: return "拿不到网络地址";
    case DlNetResultCancelled: return "连接被中断";
    case DlNetResultStorage: return "无法保存设置";
    default: return "连接超时";
    }
}
