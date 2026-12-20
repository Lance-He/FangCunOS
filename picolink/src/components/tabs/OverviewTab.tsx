import { fmtBytes, fmtDuration } from "../../api/picolink";
import type { DeviceInfo } from "../../api/types";
import { Icon } from "../ui/Icon";
import { Banner, SegBar } from "../ui/Pixel";

const RESET_TEXT: Record<string, string> = {
  poweron: "上电", sw: "软件重启", panic: "崩溃", int_wdt: "看门狗", task_wdt: "看门狗", wdt: "看门狗",
  brownout: "掉电检测", deepsleep: "深睡唤醒",
};

interface Props {
  info: DeviceInfo | null;
  error: string | null;
  onReboot: () => void;
}

function v<T>(x: T | null | undefined, f: (x: T) => string = String): string {
  return x == null ? "—" : f(x);
}

/** 概览：系统、内存、电池、存储、网络五张小方卡；关键数字用大号像素字 */
export function OverviewTab({ info, error, onReboot }: Props) {
  if (!info) return <p className="muted dots">{error ?? "正在读取设备信息"}</p>;
  const card = info.card;
  const used = card?.total != null && card.free != null && card.total > 0 ? 1 - card.free / card.total : null;
  const bat = info.battery;
  const mem = info.mem;
  // 内存条：历史最低可用 / 当前可用（越满说明最紧张时也还剩得多）
  const memRatio = (min: number | null | undefined, free: number | null | undefined) => (min != null && free ? Math.min(1, min / free) : null);

  return (
    <div className="tab-scroll">
      {error && <Banner kind="error">刷新失败：{error}</Banner>}
      {/* 状态大字：电量 · Wi-Fi · 内存 */}
      <div className="ov-strip">
        <span className="ov-strip-item" title="电量">
          <Icon name="battery" size={32} />
          {bat?.valid && bat.percent != null ? `${bat.percent}%` : "—"}
        </span>
        <span className="ov-strip-item" title="Wi-Fi 信号">
          <Icon name="wifi" size={32} />
          {info.net?.rssi != null ? `${info.net.rssi} dBm` : "—"}
        </span>
        <span className="ov-strip-item" title="内部 RAM 可用">
          <Icon name="app" size={32} />
          {fmtBytes(mem?.internal_free)}
        </span>
      </div>
      <div className="ov-grid">
        <section className="card ov-sys">
          <div className="card-title">
            <Icon name="chip" />
            <h3 className="grow">系统</h3>
          </div>
          <div className="big-line">
            <span className="big-3">{info.os_version}</span>
            <span className="mono muted">build {info.build}</span>
          </div>
          <dl className="kv kv-tight">
            <dt>APP 接口</dt><dd>{info.api}</dd>
            <dt>ESP-IDF</dt><dd>{info.idf}</dd>
            <dt>运行分区</dt><dd>{v(info.partition)}{info.ota_slots != null && <span className="muted">（共 {info.ota_slots} 个 OTA 槽位）</span>}</dd>
            <dt>已运行</dt><dd>{fmtDuration(info.uptime_s)}</dd>
            <dt>上次复位</dt><dd>{v(info.reset_reason, (r) => RESET_TEXT[r] ?? r)}</dd>
            <dt>自动退回</dt>
            <dd>
              {info.rolled_back ? (
                <span className="tag tag-hatch"><span>是（新固件连续崩溃，已退回 factory）</span></span>
              ) : info.rolled_back == null ? "—" : "否"}
            </dd>
            <dt>当前 APP</dt><dd>{info.screen?.app ?? "无（桌面）"}{info.screen?.locked && " · 锁屏中"}</dd>
          </dl>
        </section>

        <section className="card">
          <div className="card-title">
            <Icon name="battery" />
            <h3 className="grow">电池</h3>
            {bat?.charging && <span className="tag tag-solid">充电中</span>}
            {bat?.full && <span className="tag"><Icon name="ok" />已充满</span>}
          </div>
          <div className="big-line">
            <span className="big-4">{bat?.valid ? v(bat.percent) : "—"}</span>
            <span className="big-unit">%</span>
          </div>
          <SegBar value={bat?.valid && bat.percent != null ? bat.percent / 100 : null} cells={10} label="电量" />
          {bat?.valid && bat.percent != null && bat.percent < 30 && !bat.charging && (
            <span className="tag tag-hatch"><span>低于 30%，升级固件前请先充电</span></span>
          )}
        </section>

        <section className="card">
          <div className="card-title">
            <Icon name="app" />
            <h3 className="grow">内存</h3>
          </div>
          <div className="mem-row">
            <span>内部 RAM</span>
            <span className="big-2-num">{fmtBytes(mem?.internal_free)}</span>
          </div>
          <SegBar value={memRatio(mem?.internal_min, mem?.internal_free)} cells={10} label="内部 RAM 历史最低 / 当前可用" />
          <span className="muted">历史最低 {fmtBytes(mem?.internal_min)}</span>
          <div className="mem-row">
            <span>PSRAM</span>
            <span className="big-2-num">{fmtBytes(mem?.psram_free)}</span>
          </div>
          <SegBar value={memRatio(mem?.psram_min, mem?.psram_free)} cells={10} label="PSRAM 历史最低 / 当前可用" />
          <span className="muted">历史最低 {fmtBytes(mem?.psram_min)}</span>
        </section>

        <section className="card">
          <div className="card-title">
            <Icon name="save" />
            <h3 className="grow">存储卡</h3>
          </div>
          {!card?.present ? (
            <p className="big-line"><Icon name="close" size={32} />没有卡</p>
          ) : !card.mounted ? (
            <p className="big-line"><Icon name="warn" size={32} />未挂载</p>
          ) : (
            <>
              <div className="big-line">
                <span className="big-3">{fmtBytes(card.free)}</span>
                <span className="muted">可用</span>
              </div>
              <SegBar value={used} cells={10} label="已用" />
              <span className="muted">
                已用 {used == null ? "—" : `${Math.round(used * 100)}%`} · 共 {fmtBytes(card.total)} · APP 占 {fmtBytes(card.apps_bytes)}
              </span>
            </>
          )}
        </section>

        <section className="card">
          <div className="card-title">
            <Icon name="wifi" />
            <h3 className="grow">网络与时间</h3>
          </div>
          <dl className="kv kv-tight">
            <dt>Wi-Fi</dt><dd>{v(info.net?.ssid)}{info.net?.rssi != null && <span className="muted">（{info.net.rssi} dBm）</span>}</dd>
            <dt>IP</dt><dd className="mono selectable">{v(info.net?.ip)}</dd>
            {/* local_unix 已含 UTC+8，按 UTC 格式化就是设备上显示的时间；valid=false 时为 null */}
            <dt>设备时间</dt>
            <dd>{info.time?.valid && info.time.local_unix != null ? new Date(info.time.local_unix * 1000).toLocaleString("zh-CN", { timeZone: "UTC" }) : "未校时"}</dd>
            <dt>屏幕</dt><dd>{info.screen ? `${info.screen.w} × ${info.screen.h}` : "—"}</dd>
          </dl>
        </section>
      </div>
      <div className="row">
        <span className="grow muted">每 5 秒自动刷新</span>
        <button className="btn" onClick={onReboot}>
          <Icon name="refresh" />
          重启设备
        </button>
      </div>
    </div>
  );
}
