import { IDLE_CHOICES } from "../session/idle";
import { Icon } from "./ui/Icon";
import { usePrefs } from "./ui/prefs";
import type { UiScale } from "./ui/scale";

/** 设置：存在本机 */
export function SettingsPage({ scale }: { scale: UiScale }) {
  const { prefs, set } = usePrefs();
  return (
    <div className="page">
      <div className="page-head">
        <Icon name="gear" size={32} />
        <h2 className="grow">设置</h2>
      </div>

      <section className="card">
        <div className="card-title">
          <h3 className="grow">显示</h3>
        </div>
        <label className="check">
          <input type="checkbox" checked={prefs.flash} onChange={(e) => set({ flash: e.target.checked })} />
          <i className="check-box">{prefs.flash && <Icon name="ok" />}</i>
          切换页面时反色闪一下（模仿墨水屏全刷）
        </label>
        <label className="check">
          <input type="checkbox" checked={prefs.pin} onChange={(e) => set({ pin: e.target.checked })} />
          <i className="check-box">{prefs.pin && <Icon name="ok" />}</i>
          窗口置顶
        </label>
      </section>

      <section className="card">
        <div className="card-title">
          <h3 className="grow">界面倍数</h3>
        </div>
        <p className="muted">1 个设计像素 = n 个物理像素。只用整数倍，像素字和阶梯边角才不会糊。</p>
        <div className="seg">
          {(["auto", 1, 2, 3] as const).map((v) => {
            const ok = v === "auto" || scale.allowed(v);
            return (
              <button
                key={v}
                className={`btn btn-small ${prefs.scale === v ? "is-on" : ""}`}
                disabled={!ok}
                title={ok ? "" : "这块显示器放不下这一档的窗口"}
                onClick={() => set({ scale: v })}
              >
                {v === "auto" ? "自动" : `${v}×`}
              </button>
            );
          })}
        </div>
        <span className="muted">
          现在：屏幕缩放 {Math.round(scale.dpr * 100)}%，界面 {scale.n}×，镜像 {scale.n === 1 ? "½" : scale.n === 2 ? "1:1" : "1.5 倍"}
        </span>
      </section>

      <section className="card">
        <div className="card-title">
          <h3 className="grow">空闲自动断开</h3>
        </div>
        <p className="muted">
          连着设备时，在 PicoLink 窗口里这么久没有鼠标、键盘操作，就断开连接，设备随后恢复自动锁屏和睡眠。升级固件、安装或卸载 APP 时不计时。配对会保留，再点“连接”就行。
        </p>
        <div className="seg">
          {IDLE_CHOICES.map((v) => (
            <button key={v} className={`btn btn-small ${prefs.idleMin === v ? "is-on" : ""}`} onClick={() => set({ idleMin: v })}>
              {v === 0 ? "关闭" : `${v} 分钟`}
            </button>
          ))}
        </div>
      </section>

      <section className="card">
        <div className="card-title">
          <h3 className="grow">关于</h3>
        </div>
        <p className="muted">像素字体：Fusion Pixel Font（SIL OFL 1.1），许可证随程序放在 licenses/fonts 目录。</p>
      </section>
    </div>
  );
}
