import { getCurrentWindow } from "@tauri-apps/api/window";
import type { LinkState } from "../api/types";
import { Icon } from "./ui/Icon";
import { usePrefs } from "./ui/prefs";

export interface HeaderLink {
  state: LinkState | "none";
  name?: string;
}

/**
 * 面板页眉（32 px）：可拖动窗口；左边是连接状态，右边最小化、置顶、关闭。
 * 异形窗口固定大小，没有最大化。
 */
export function PanelHeader({ link }: { link: HeaderLink }) {
  const win = getCurrentWindow();
  const { prefs, set } = usePrefs();
  return (
    <header className="panel-header" data-tauri-drag-region>
      <div className="ph-link" data-tauri-drag-region>
        <LinkText link={link} />
      </div>
      <button className="tb-btn" title="最小化" aria-label="最小化" onClick={() => win.minimize()}>
        <Icon name="min" />
      </button>
      <button
        className={`tb-btn ${prefs.pin ? "is-on" : ""}`}
        title={prefs.pin ? "取消置顶" : "窗口置顶"}
        aria-label="窗口置顶"
        aria-pressed={prefs.pin}
        onClick={() => set({ pin: !prefs.pin })}
      >
        <Icon name={prefs.pin ? "pinOn" : "pin"} />
      </button>
      <button className="tb-btn tb-close" title="关闭" aria-label="关闭" onClick={() => win.close()}>
        <Icon name="close" />
      </button>
    </header>
  );
}

function LinkText({ link }: { link: HeaderLink }) {
  switch (link.state) {
    case "online":
      return (
        <span className="tb-link">
          <i className="glyph-dot" /> {link.name} 已连接
        </span>
      );
    case "reconnecting":
      return (
        <span className="tb-link">
          <i className="glyph-ring blink" /> 正在重连… {link.name}
        </span>
      );
    case "unauthorized":
      return (
        <span className="tb-link">
          <Icon name="close" /> 已断开（需要重新配对）
        </span>
      );
    case "closed":
      return (
        <span className="tb-link">
          <Icon name="close" /> 已断开 {link.name}
        </span>
      );
    default:
      return (
        <span className="tb-link">
          <Icon name="close" /> 未连接
        </span>
      );
  }
}
