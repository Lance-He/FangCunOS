/*
 * System status (3 pages) and TF card page (M2.2 spec §4.2, §4.3). The data is
 * read on entry, on a page change and on "刷新"; the pages only draw what was read.
 */
#include <stdio.h>
#include <string.h>

#include "desktop_internal.h"
#include "pos_log.h"

/* ---- System status ---- */

void desktop_sys_load(Desktop* d) {
    pos_sys_info(&d->sys);
}

typedef struct {
    PosCanvas* c;
    int row;
} Rows;

static void group(Rows* r, const char* title) {
    frame_info_group_rect(r->c, dl_sys_info_row(r->row++), title);
}

static void item(Rows* r, const char* label, const char* value) {
    frame_info_row_rect(r->c, dl_sys_info_row(r->row++), label, value);
}

static void sys_page_run(Rows* r, const PosSysInfo* s) {
    char v[64];
    group(r, "运行");
    snprintf(v, sizeof v, "PicoOS %s", s->os_version);
    item(r, "系统版本", v);
    dl_fmt_build(v, sizeof v, s->build);
    item(r, "构建时间", v);
    dl_fmt_uptime(v, sizeof v, s->uptime_sec);
    item(r, "已运行", v);
    dl_fmt_reset_reason(v, sizeof v, s->reset_reason);
    item(r, "本次启动", v);
    dl_fmt_cpu_load(v, sizeof v, s->cpu_load_valid, s->cores, s->cpu_load_pct[0], s->cpu_load_pct[1]);
    item(r, "处理器占用", v);
    snprintf(v, sizeof v, "%u", (unsigned)s->task_count);
    item(r, "任务数", v);
    group(r, "内存");
    dl_fmt_free_total(v, sizeof v, s->internal_free, s->internal_total, false);
    item(r, "内部内存", v);
    dl_fmt_kib(v, sizeof v, s->internal_min_free);
    item(r, "内部内存最低", v);
    dl_fmt_free_total(v, sizeof v, s->psram_free, s->psram_total, true);
    item(r, "外部内存", v);
    dl_fmt_app_heap(v, sizeof v, s->app_running, s->app_heap_used, s->app_heap_total);
    item(r, "应用内存区", v);
    dl_fmt_firmware(v, sizeof v, s->firmware_bytes, s->firmware_partition_bytes);
    item(r, "固件", v);
}

static void sys_page_chip(Rows* r, const PosSysInfo* s) {
    char v[64];
    group(r, "芯片");
    dl_fmt_chip(v, sizeof v, s->chip_model, s->chip_rev_major, s->chip_rev_minor);
    item(r, "型号", v);
    dl_fmt_cpu(v, sizeof v, s->cores, s->cpu_mhz);
    item(r, "处理器", v);
    dl_fmt_mib0(v, sizeof v, s->flash_bytes);
    item(r, "闪存", v);
    dl_fmt_mib0(v, sizeof v, s->psram_total);
    item(r, "外部内存", v);
    dl_fmt_mac(v, sizeof v, s->mac);
    item(r, "MAC 地址", v);
    group(r, "屏幕");
    item(r, "面板", "E0470 · 684 × 1216 · 16 级灰");
    dl_fmt_vcom(v, sizeof v, s->vcom_mv, s->vcom_from_pmu);
    item(r, "屏幕电压 VCOM", v);
    dl_fmt_times(v, sizeof v, s->disp_presents);
    item(r, "刷新次数", v);
    dl_fmt_times(v, sizeof v, s->disp_promoted);
    item(r, "自动整刷", v);
    dl_fmt_times(v, sizeof v, s->disp_underruns);
    item(r, "供数不足", v);
    snprintf(v, sizeof v, "%d MHz", s->pclk_mhz);
    item(r, "像素时钟", v);
}

static void sys_page_power(Rows* r, const PosSysInfo* s) {
    char v[64];
    group(r, "电源");
    dl_fmt_battery(v, sizeof v, s->power_valid, s->battery_mv, s->soc_permille);
    item(r, "电池", v);
    item(r, "充电", dl_fmt_charge(s->charging, s->charge_full));
    dl_fmt_pmu(v, sizeof v, s->pmu_fw);
    item(r, "电源芯片", v);
    dl_fmt_temp(v, sizeof v, s->pmu_temp_centi);
    item(r, "芯片温度", v);
    dl_fmt_faults(v, sizeof v, s->pmu_faults);
    item(r, "故障标志", v);
    group(r, "外设");
    dl_fmt_device(v, sizeof v, "CST836U", s->touch_ok);
    item(r, "触摸", v);
    dl_fmt_device(v, sizeof v, "SC7A20H", s->imu_ok);
    item(r, "加速度计", v);
    dl_fmt_i2c(v, sizeof v, s->i2c_online, s->i2c_total);
    item(r, "I2C 设备", v);
    dl_fmt_guard(v, sizeof v, s->guard_ok, s->guard_sealed, s->guard_denied);
    item(r, "安全门", v);
}

static void draw_sys_tabs(PosCanvas* c, int active) {
    pos_canvas_fill_rect(c, 0, DL_FOOTER_RULE_Y, DL_SCREEN_W, DL_FOOTER_RULE_H, POS_GRAY_BLACK);
    const DlRect seg = DL_SYS_SEG_RECT;
    pos_canvas_round_rect(c, seg.x, seg.y, seg.w, seg.h, DL_SYS_SEG_RADIUS, 0, POS_GRAY_WHITE);
    pos_canvas_round_rect(c, seg.x, seg.y, seg.w, seg.h, DL_SYS_SEG_RADIUS, DL_BUTTON_LINE, POS_GRAY_BLACK);
    static const char* const k_tabs[DL_SYS_TABS] = { "运行", "硬件", "电源" };
    for (int i = 0; i < DL_SYS_TABS; i++) {
        const DlRect r = dl_sys_tab(i);
        const bool on = i == active;
        if (on) {
            pos_canvas_round_rect(c, r.x + DL_SYS_SEG_INSET, r.y + DL_SYS_SEG_INSET,
                                  r.w - 2 * DL_SYS_SEG_INSET, r.h - 2 * DL_SYS_SEG_INSET,
                                  DL_SYS_SEG_INNER_RADIUS, 0, POS_GRAY_BLACK);
            desktop_text_box(c, r, DL_SYS_TAB_TEXT_SIZE, PosFontBold, POS_GRAY_WHITE, PosAlignCenter, k_tabs[i]);
        } else {
            desktop_text_box(c, r, DL_SYS_TAB_TEXT_SIZE, PosFontBold, POS_GRAY_BLACK, PosAlignCenter, k_tabs[i]);
            if (i + 1 < DL_SYS_TABS && i + 1 != active) {
                const int div_x = r.x + r.w - 1;
                pos_canvas_fill_rect(c, div_x, r.y + 18, 2, r.h - 36, 10);
            }
        }
    }
}

void desktop_sys_draw(Desktop* d, PosCanvas* c) {
    if (d->page < 0) d->page = 0;
    if (d->page >= DESKTOP_SYS_PAGES) d->page = DESKTOP_SYS_PAGES - 1;
    frame_draw(c, "系统状态", "刷新", true, "返回");
    draw_sys_tabs(c, d->page);
    Rows r = { c, 0 };
    switch (d->page) {
    case 0: sys_page_run(&r, &d->sys); break;
    case 1: sys_page_chip(&r, &d->sys); break;
    default: sys_page_power(&r, &d->sys); break;
    }
}

/* ---- TF card ---- */

void desktop_card_load(Desktop* d) {
    memset(&d->card, 0, sizeof d->card);
    const esp_err_t err = pos_card_detail(&d->card);
    if (err != ESP_OK) d->card.mounted = false;
}

static DlCardState card_state(const PosCardDetail* k) {
    return dl_card_state(k->present, k->mounted, k->needs_format);
}

uint8_t desktop_card_buttons(const Desktop* d) {
    return (d->card.mounted && !d->speed_running && !d->app_running) ? 1u : 0u;
}

static void draw_usage_bar(PosCanvas* c, int row, uint64_t used, uint64_t total) {
    const DlRect r = dl_info_row(row);
    const int y = r.y + (r.h - DL_USAGE_BAR_H) / 2;
    const int rad = DL_USAGE_BAR_H / 2;
    pos_canvas_round_rect(c, r.x, y, r.w, DL_USAGE_BAR_H, rad, DL_USAGE_BAR_LINE, POS_GRAY_BLACK);
    const int inner_w = r.w - 2 * DL_USAGE_BAR_LINE;
    const int fill = dl_usage_fill(used, total, inner_w);
    if (fill > 0) {
        const int inner_h = DL_USAGE_BAR_H - 2 * DL_USAGE_BAR_LINE;
        const int inner_r = inner_h / 2;
        if (fill >= inner_h) {
            pos_canvas_round_rect(c, r.x + DL_USAGE_BAR_LINE, y + DL_USAGE_BAR_LINE, fill, inner_h,
                                  inner_r, 0, POS_GRAY_BLACK);
        } else {
            pos_canvas_fill_rect(c, r.x + DL_USAGE_BAR_LINE, y + DL_USAGE_BAR_LINE, fill, inner_h,
                                 POS_GRAY_BLACK);
        }
    }
}

static const char* speed_label(const Desktop* d) {
    return d->speed_running ? "测试中…" : "测试读写速度";
}

void desktop_card_draw(Desktop* d, PosCanvas* c) {
    frame_draw(c, "TF 卡", "刷新", true, "返回");
    const PosCardDetail* k = &d->card;
    const DlCardState state = card_state(k);
    frame_info_row(c, 0, "状态", dl_fmt_card_status(state));
    if (!k->mounted) {
        const char* msg;
        const char* hint;
        frame_card_empty(state, &msg, &hint);
        frame_message(c, 500, msg, hint);
        frame_big_button_styled(c, dl_big_button(DlViewCard, 0), speed_label(d), FrameBtnPrimary, false);
        return;
    }
    char v[64];
    const uint64_t used = k->capacity_bytes > k->free_bytes ? k->capacity_bytes - k->free_bytes : 0;
    frame_info_row(c, 1, "卡名", k->name[0] != '\0' ? k->name : "—");
    dl_fmt_fs(v, sizeof v, k->fat_type, k->cluster_bytes);
    frame_info_row(c, 2, "文件系统", v);
    dl_fmt_size(v, sizeof v, k->capacity_bytes);
    frame_info_row(c, 3, "总容量", v);
    dl_fmt_size(v, sizeof v, used);
    frame_info_row(c, 4, "已用", v);
    draw_usage_bar(c, 5, used, k->capacity_bytes);
    dl_fmt_size(v, sizeof v, k->free_bytes);
    frame_info_row(c, 6, "可用", v);
    dl_fmt_card_apps(v, sizeof v, k->apps_count, k->apps_bytes);
    frame_info_row(c, 7, "应用", v);
    dl_fmt_size(v, sizeof v, k->log_bytes);
    frame_info_row(c, 8, "事件日志", v);
    PosCardSpeed sp;
    pos_card_speed_result(&sp);
    dl_fmt_speed(v, sizeof v, d->speed_running, sp.done, sp.err == ESP_OK, sp.write_kib_s, sp.read_kib_s);
    frame_info_row(c, 9, "读写速度", v);
    frame_big_button_styled(c, dl_big_button(DlViewCard, 0), speed_label(d), FrameBtnPrimary,
                            desktop_card_buttons(d) != 0);
}

void desktop_card_speed(Desktop* d) {
    const esp_err_t err = pos_card_speed_start();
    if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) {
        POS_LOGW(DESKTOP_TAG, "speed test not started: %d", (int)err);
        desktop_notice_show(d, "无法测试", "TF 卡不可用");
        return;
    }
    d->speed_running = true;
    // The button text is the feedback: black and white, button only.
    PosCanvas* c = pos_gui_desktop_canvas();
    const DlRect b = dl_big_button(DlViewCard, 0);
    desktop_fill(c, b, POS_GRAY_WHITE);
    frame_big_button_styled(c, b, speed_label(d), FrameBtnPrimary, true);
    desktop_present(PosRefreshFast, &b);
}

void desktop_card_test_done(Desktop* d) {
    d->speed_running = false;
    if (d->app_running || d->view != DlViewCard) return;
    desktop_card_load(d);
    desktop_redraw_page(d);
}
