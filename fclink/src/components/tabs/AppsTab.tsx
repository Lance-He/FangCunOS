import { fmtBytes } from "../../api/fclink";
import type { AppRecord } from "../../api/types";
import { useApps } from "../../hooks/useApps";
import { Icon } from "../ui/Icon";
import { Banner, SegBar, useDialog } from "../ui/Pixel";

/** 固件 0.5.0 起才有启动、停止、重新启用（协议 §3.6.1）；旧固件上按钮不可用时的说明 */
const OLD_FW = "设备固件太旧：远程启动、停止、重新启用要 FangCunOS 0.5.0 起";

/**
 * 应用：安装区 + 列表。图标是设备的 96×96 灰阶图按 ½ 显示。
 * 每行：运行中 / 已停用标记；启动或停止、重新启用、卸载按钮。不能运行的行用斜线网点底。
 */
export function AppsTab() {
  const a = useApps();
  const dialog = useDialog();
  const p = a.progress;
  const running = a.list?.running ?? null;
  const runningName = a.list?.apps.find((x) => x.dir === running)?.name ?? running ?? "";

  const uninstall = async (app: AppRecord) => {
    const r = await dialog.confirmCheck({
      title: "卸载 APP",
      text: `确定卸载“${app.name}”？设备上的这个 APP 目录（${app.dir}）会被删除。`,
      ok: "卸载",
      danger: true,
      // 只有设备说有数据时才给这个选项（旧固件没有 has_data，也不支持删数据）
      check: app.has_data ? { label: "同时删除它的数据（存档、设置等，删了找不回来）" } : undefined,
    });
    if (r.ok) a.uninstall(app.dir, app.name, r.checked);
  };

  return (
    <div className="tab-scroll">
      <section className="card">
        <div className="card-title">
          <Icon name="upload" />
          <h3 className="grow">安装 APP</h3>
          <button className="btn btn-small" onClick={() => a.choose("folder")} disabled={a.working}>
            文件夹…
          </button>
          <button className="btn btn-small" onClick={() => a.choose("zip")} disabled={a.working}>
            .zip…
          </button>
        </div>
        {a.pending && (
          <div className="row">
            <div className="grow">
              <div>
                {a.pending.summary.name} {a.pending.summary.version} <span className="muted mono">({a.pending.summary.dir})</span>
              </div>
              <div className="muted">
                {a.pending.summary.files} 个文件，{fmtBytes(a.pending.summary.bytes)}
              </div>
            </div>
            <button className="btn btn-primary" onClick={a.install} disabled={a.working}>
              <Icon name="upload" />
              {a.working ? "安装中…" : "安装到设备"}
            </button>
            <button className="btn" onClick={() => a.setPending(null)} disabled={a.working}>
              取消
            </button>
          </div>
        )}
        {p && a.working && (
          <div className="col">
            <span className="muted">{p.stage === "commit" ? "正在提交并校验 manifest…" : `上传 ${p.index + 1}/${p.count}：${p.file}`}</span>
            <SegBar value={p.stage === "commit" ? 1 : p.total ? p.sent / p.total : 0} cells={20} label="安装进度" />
          </div>
        )}
        {!a.pending && !(p && a.working) && (
          <p className="muted">文件夹或 .zip 里要有 manifest.json；设备上的目录名就是 manifest 的 id（例如 com.fangcun.sketch）。</p>
        )}
      </section>

      {a.notice && <Banner kind={a.notice.warn ? "warn" : "ok"}>{a.notice.text}</Banner>}
      {a.error && <Banner kind="error">{a.error}</Banner>}

      <section className="card">
        <div className="card-title">
          <Icon name="app" />
          <h3 className="grow">已安装{a.list ? `（${a.list.apps.length}）` : ""}</h3>
          {a.manageable && running && (
            <button className="btn btn-small" disabled={a.working} onClick={() => a.stop(runningName)} title={`停止正在运行的 ${runningName}`}>
              <Icon name="stopSq" />
              停止
            </button>
          )}
          <button className="btn btn-small" onClick={a.refresh} disabled={a.working}>
            <Icon name="refresh" />
            刷新
          </button>
        </div>
        {a.list && a.list.apps.length > 0 && !a.manageable && (
          <div className="app-oldfw">
            <Icon name="warn" />
            <span>{OLD_FW}。安装和卸载照常可用。</span>
          </div>
        )}
        {!a.list ? (
          <p className="muted dots">正在读取</p>
        ) : a.list.apps.length === 0 ? (
          <p className="muted">卡上没有 APP。</p>
        ) : (
          <div className="app-list">
            {a.list.apps.map((app) => (
              <AppRow
                key={app.dir}
                app={app}
                icon={a.icons[app.dir]}
                running={running === app.dir}
                otherRunning={running != null && running !== app.dir ? runningName : null}
                manageable={a.manageable}
                working={a.working}
                onLaunch={() => a.launch(app.dir, app.name)}
                onStop={() => a.stop(app.name)}
                onEnable={() => a.enable(app.dir, app.name)}
                onUninstall={() => uninstall(app)}
              />
            ))}
          </div>
        )}
      </section>
    </div>
  );
}

interface RowProps {
  app: AppRecord;
  icon: string | undefined;
  running: boolean;
  /** 别的 APP 正在运行时它的名字（启动会先关掉它） */
  otherRunning: string | null;
  manageable: boolean;
  working: boolean;
  onLaunch: () => void;
  onStop: () => void;
  onEnable: () => void;
  onUninstall: () => void;
}

function AppRow({ app, icon, running, otherRunning, manageable, working, onLaunch, onStop, onEnable, onUninstall }: RowProps) {
  const disabled = !!app.disabled;
  const canLaunch = manageable && app.runnable && !disabled && !working;
  const launchTitle = !manageable
    ? OLD_FW
    : !app.runnable
      ? "这版固件不能运行它"
      : disabled
        ? "已停用，先重新启用"
        : otherRunning
          ? `在设备上启动（会先关掉正在运行的 ${otherRunning}）`
          : "在设备上启动";

  return (
    <div className={`app-row ${app.runnable && !disabled ? "" : "hatch"} ${running ? "is-running" : ""}`}>
      <span className="app-icon">{icon ? <img src={icon} alt="" /> : <Icon name="app" size={48} />}</span>
      <div className="app-main">
        <div className="app-head">
          <span className="app-name">{app.name}</span>
          <span className="muted">{app.version}</span>
          {running && (
            <span className="tag tag-solid">
              <i className="glyph-dot" />
              运行中
            </span>
          )}
          {disabled && (
            <span className="tag tag-hatch">
              <span>已停用</span>
            </span>
          )}
        </div>
        <div className="muted mono">
          {app.dir} · {fmtBytes(app.bytes)}
          {!!app.crashes && !disabled && ` · 出错 ${app.crashes} 次`}
        </div>
        {!app.runnable && (
          <div className="app-reason">
            <Icon name="close" />
            <span>不能运行：{app.reason || "设备没有说明原因"}</span>
          </div>
        )}
        {disabled && (
          <div className="app-reason">
            <Icon name="warn" />
            <span>连续出错 {app.crashes ?? 2} 次，已停用。重新启用后才能启动。</span>
          </div>
        )}
        <div className="app-actions">
          {running ? (
            <button className="btn btn-small btn-primary" disabled={working || !manageable} onClick={onStop} title={manageable ? "停止，设备回到桌面" : OLD_FW}>
              <Icon name="stopSq" />
              停止
            </button>
          ) : (
            <button className="btn btn-small btn-primary" disabled={!canLaunch} onClick={onLaunch} title={launchTitle}>
              <Icon name="play" />
              启动
            </button>
          )}
          {disabled && (
            <button className="btn btn-small" disabled={working || !manageable} onClick={onEnable} title={manageable ? "崩溃计数归零，不会立刻启动" : OLD_FW}>
              <Icon name="refresh" />
              重新启用
            </button>
          )}
          <span className="grow" />
          <button className="btn btn-small" disabled={working || running} title={running ? (manageable ? "正在运行的 APP 不能卸载，先停止" : "正在运行的 APP 不能卸载，先在设备上退出它") : "从设备上删除"} onClick={onUninstall}>
            <Icon name="trash" />
            卸载
          </button>
        </div>
      </div>
    </div>
  );
}
