import { useState } from "react";
import type { DeviceEntry } from "../api/types";
import { Icon } from "./ui/Icon";

interface Props {
  devices: DeviceEntry[];
  scanning: boolean;
  onToggleScan: () => void;
  onOpen: (d: DeviceEntry) => void;
  onForget: (d: DeviceEntry) => void;
  onAddManual: (addr: string) => Promise<DeviceEntry | null>;
  adding: boolean;
  manualError: string | null;
  busy: boolean;
}

/** 设备列表：每台设备一张方卡；最后一张是“手动添加” */
export function DeviceList(p: Props) {
  const [addr, setAddr] = useState("");

  return (
    <div className="page">
      <div className="page-head">
        <h2 className="grow">局域网里的设备</h2>
        <span className="scan-state">
          {p.scanning ? (
            <>
              <i className="glyph-ring blink" />
              <span className="dots">扫描中</span>
            </>
          ) : (
            <>
              <Icon name="pause" />
              已暂停扫描
            </>
          )}
        </span>
        <button className="btn" onClick={p.onToggleScan}>
          <Icon name={p.scanning ? "pause" : "refresh"} />
          {p.scanning ? "暂停扫描" : "继续扫描"}
        </button>
      </div>

      <div className="device-grid">
        {p.devices.map((d) => (
          <div className={`card device-card ${d.online ? "" : "is-offline"}`} key={d.device_id}>
            <div className="device-card-head">
              <span className="device-icon">
                <Icon name="device" size={48} />
              </span>
              <div className="grow">
                <div className="device-name">{d.name}</div>
                <div className="mono">{d.host}:{d.port}</div>
              </div>
            </div>
            <div className="device-tags">
              {d.online ? (
                <span className="tag tag-solid">
                  <i className="glyph-dot" />
                  在线
                </span>
              ) : (
                <span className="tag tag-weak">
                  <i className="glyph-ring" />
                  离线（上次的地址）
                </span>
              )}
              {d.has_token ? (
                <span className="tag">
                  <Icon name="ok" />
                  已配对
                </span>
              ) : (
                <span className="tag tag-weak">未配对</span>
              )}
              {d.too_new && (
                <span className="tag tag-hatch">
                  <span>请更新 FCLink</span>
                </span>
              )}
              {d.manual && <span className="tag tag-weak">手动添加</span>}
            </div>
            <dl className="kv kv-tight">
              <dt>系统</dt>
              <dd>
                FangCunOS {d.os_version || "?"} {d.build && <span className="muted mono">({d.build})</span>}
              </dd>
              <dt>设备 ID</dt>
              <dd className="mono selectable">{d.device_id}</dd>
            </dl>
            <div className="row row-end">
              {d.has_token && (
                <button className="btn btn-small" onClick={() => p.onForget(d)} title="删除这台电脑上的令牌，并通知设备">
                  <Icon name="unlink" />
                  取消配对
                </button>
              )}
              <button className="btn btn-primary" disabled={p.busy || d.too_new || (!d.online && !d.has_token)} onClick={() => p.onOpen(d)}>
                <Icon name={d.has_token ? "arrow" : "plus"} />
                {d.has_token ? "连接" : "配对"}
              </button>
            </div>
          </div>
        ))}

        <div className="card device-card">
          <div className="device-card-head">
            <span className="device-icon">
              <Icon name="plus" size={48} />
            </span>
            <div className="grow">
              <div className="device-name">手动添加</div>
              <div className="muted">广播被路由器挡住时用</div>
            </div>
          </div>
          <form
            className="col"
            onSubmit={async (e) => {
              e.preventDefault();
              if (addr.trim() && (await p.onAddManual(addr))) setAddr("");
            }}
          >
            <input className="input" placeholder="192.168.1.23 或 192.168.1.23:7880" value={addr} onChange={(e) => setAddr(e.target.value)} />
            <div className="row row-end">
              <button className="btn" type="submit" disabled={p.adding || !addr.trim()}>
                <Icon name="plus" />
                {p.adding ? "连接中…" : "添加"}
              </button>
            </div>
          </form>
          {p.manualError && (
            <p className="error-line">
              <Icon name="close" />
              <span>{p.manualError}</span>
            </p>
          )}
          <p className="muted">IP 在设备的“设置 → 电脑连接”页面能看到。</p>
        </div>
      </div>

      {p.devices.length === 0 && (
        <div className="empty-hint dither-12">
          <span>
            还没有发现设备。请确认：设备上“设置 → 电脑连接”已打开；设备和电脑连在同一个 Wi-Fi。也可以在右边的卡片里手动输入 IP。
          </span>
        </div>
      )}
    </div>
  );
}
