import { useCallback, useEffect, useState } from "react";
import { getCurrentWindow } from "@tauri-apps/api/window";
import { DeviceList } from "./components/DeviceList";
import { IdleScreen, PairScreen } from "./components/IdleScreens";
import { MainView, TABS } from "./components/MainView";
import { PairPage } from "./components/PairPage";
import { PanelHeader, type HeaderLink } from "./components/PanelHeader";
import { PicoArt, PicoKeys } from "./components/PicoBody";
import { ScreenMirror, type MirrorStatus } from "./components/ScreenMirror";
import { SettingsPage } from "./components/SettingsPage";
import { StatusBar } from "./components/StatusBar";
import { Icon, type IconName } from "./components/ui/Icon";
import { Banner, DialogProvider, InkFlash, useDialog } from "./components/ui/Pixel";
import { PrefsProvider, usePrefs } from "./components/ui/prefs";
import { useUiScale } from "./components/ui/scale";
import { inset, PANEL_INNER, PICO, stairClipPath, WINDOW } from "./device/pico_shape";
import { useDevices } from "./hooks/useDevices";
import { useIdleDisconnect } from "./hooks/useIdleDisconnect";
import { useSession } from "./hooks/useSession";

// 对话框等浮层要盖在面板上，位置也从形状参数来
const root = document.documentElement.style;
root.setProperty("--panel-x", `${PANEL_INNER.x}px`);
root.setProperty("--panel-y", `${PANEL_INNER.y}px`);
root.setProperty("--panel-w", `${PANEL_INNER.w}px`);
root.setProperty("--panel-h", `${PANEL_INNER.h}px`);

export default function App() {
  return (
    <PrefsProvider>
      <DialogProvider>
        <Shell />
      </DialogProvider>
    </PrefsProvider>
  );
}

/** 面板的 DOM 是方的，按面板描边以内的阶梯形裁掉四角 */
const PANEL_CLIP = stairClipPath(inset(PICO.panel, PICO.line), PANEL_INNER.x, PANEL_INNER.y);

const SETTINGS = { id: "settings", label: "设置", icon: "gear" as IconName };
const DEVICES = { id: "devices", label: "设备", icon: "wifi" as IconName };

function Shell() {
  const { prefs } = usePrefs();
  const scale = useUiScale(prefs.scale);
  const dialog = useDialog();
  const s = useSession();
  const [scanning, setScanning] = useState(true);
  const d = useDevices(scanning);
  const page = s.page;
  const connected = page.kind === "main";

  // 左侧竖排图标栏：连上时是四个页面 + 设置；没连时是设备 + 设置
  const [navMain, setNavMain] = useState("overview");
  const [navOff, setNavOff] = useState("devices");
  const nav = connected ? navMain : navOff;
  const setNav = connected ? setNavMain : setNavOff;
  const navItems = connected ? [...TABS, SETTINGS] : [DEVICES, SETTINGS];
  useEffect(() => {
    // 进入配对页、连上或断开时回到对应的主页面
    setNavOff("devices");
    if (page.kind === "main") setNavMain((t) => (t === "settings" ? "overview" : t));
  }, [page.kind]);

  // 窗口置顶
  useEffect(() => {
    getCurrentWindow()
      .setAlwaysOnTop(prefs.pin)
      .catch(() => {});
  }, [prefs.pin]);

  const [mirror, setMirror] = useState<MirrorStatus | null>(null);
  const [version, setVersion] = useState("");
  const [pairWaiting, setPairWaiting] = useState(false);
  useEffect(() => {
    if (!connected) setMirror(null);
    if (page.kind !== "pair") setPairWaiting(false);
  }, [connected, page.kind]);
  const onMirror = useCallback((m: MirrorStatus) => setMirror(m), []);

  // 空闲自动断开（M5.7）：到时间关掉开着的对话框，断开，回设备列表
  const onIdle = useCallback(() => {
    dialog.dismiss();
    s.idleClose(prefs.idleMin);
  }, [dialog, s.idleClose, prefs.idleMin]);
  const idleLeft = useIdleDisconnect(connected, prefs.idleMin, onIdle);
  const idleWarn = idleLeft != null ? `空闲 ${prefs.idleMin} 分钟，${idleLeft} 秒后自动断开 · 动一下鼠标就取消` : null;

  const link: HeaderLink = connected ? { state: s.link?.state ?? "online", name: page.conn.name } : { state: "none" };
  const led = connected ? (s.link?.state === "reconnecting" ? "blink" : s.link && s.link.state !== "online" ? "off" : "on") : "off";

  let status: (string | null | false | undefined)[];
  if (page.kind === "main") {
    const host = s.link?.host ?? page.conn.host;
    const port = s.link?.port ?? page.conn.port;
    status = [
      `帧 #${mirror?.frameId ?? 0}`,
      mirror?.latencyMs == null ? "延迟 —" : `延迟 ${(mirror.latencyMs / 1000).toFixed(1)} s`,
      `${host}:${port}`,
      `FangCunOS ${version || page.conn.hello.os_version}`,
    ];
  } else if (page.kind === "pair") {
    status = [`配对 ${page.device.name}`, `${page.device.host}:${page.device.port}`, page.device.os_version && `FangCunOS ${page.device.os_version}`];
  } else {
    status = [
      scanning ? "正在扫描（UDP 7881）" : "已暂停扫描",
      `${d.devices.filter((x) => x.online).length} 台在线`,
      `${d.devices.filter((x) => x.has_token).length} 台已配对`,
    ];
  }

  const flashKey = `${page.kind}:${nav}`;

  return (
    <div className="win" style={{ width: WINDOW.w, height: WINDOW.h }}>
      <PicoArt led={led} />

      {/* 机身里：屏幕区 + 三个键 */}
      {page.kind === "main" ? (
        <ScreenMirror offline={s.link?.state === "reconnecting"} uiN={scale.n} onStatus={onMirror} />
      ) : (
        <>
          {page.kind === "pair" ? <PairScreen waiting={pairWaiting} name={page.device.name} /> : <IdleScreen />}
          <PicoKeys disabled onPress={() => {}} />
        </>
      )}

      {/* 纸片面板 */}
      <div className="panel" style={{ left: PANEL_INNER.x, top: PANEL_INNER.y, width: PANEL_INNER.w, height: PANEL_INNER.h, clipPath: PANEL_CLIP }}>
        <PanelHeader link={link} />
        <div className="panel-mid">
          <nav className="rail" aria-label="页面">
            {navItems.map((t) => (
              <button
                key={t.id}
                className={`rail-btn ${nav === t.id ? "is-active" : ""}`}
                aria-current={nav === t.id ? "page" : undefined}
                title={t.label}
                onClick={() => setNav(t.id)}
              >
                <Icon name={t.icon} />
                <span>{t.label}</span>
              </button>
            ))}
            <span className="grow" />
            {connected && (
              <button className="rail-btn" title="断开与设备的连接，回到设备列表" onClick={s.close}>
                <Icon name="unlink" />
                <span>断开</span>
              </button>
            )}
          </nav>

          <main className="panel-content">
            <div className="banners">
              {page.kind === "main" && s.link && s.link.state !== "online" && (
                <Banner kind={s.link.state === "reconnecting" ? "warn" : "error"}>{s.link.message}</Banner>
              )}
              {page.kind === "main" && s.link?.state === "online" && s.link.message.startsWith("已重新连接") && <Banner kind="ok">{s.link.message}</Banner>}
              {page.kind === "main" && mirror?.inputError && <Banner kind="error">{mirror.inputError}</Banner>}
              {page.kind === "main" && mirror?.frameError && <Banner kind="error">{mirror.frameError}</Banner>}
              {page.kind === "devices" && s.notice && (
                <Banner kind="warn" onClose={() => s.setNotice(null)}>
                  {s.notice}
                </Banner>
              )}
              {page.kind === "devices" && s.error && (
                <Banner kind="error" onClose={() => s.setError(null)}>
                  {s.error}
                </Banner>
              )}
            </div>

            {nav === "settings" && <SettingsPage scale={scale} />}
            {/* 设置页盖在上面时，下面的页面保持挂载（日志继续收集、配对不中断） */}
            <div className="panel-page" style={{ display: nav === "settings" ? "none" : undefined }}>
              {page.kind === "main" ? (
                <MainView conn={page.conn} tab={navMain} onVersion={setVersion} />
              ) : page.kind === "pair" ? (
                <PairPage
                  device={page.device}
                  notice={s.error}
                  onBack={s.back}
                  onPaired={() => s.open({ ...page.device, has_token: true })}
                  onWaiting={setPairWaiting}
                />
              ) : (
                <DeviceList
                  devices={d.devices}
                  scanning={scanning}
                  onToggleScan={() => setScanning((x) => !x)}
                  onOpen={s.open}
                  onForget={async (dev) => {
                    const ok = await dialog.confirm({
                      title: "取消配对",
                      text: `取消与 ${dev.name} 的配对？这台电脑上的令牌会删除，并通知设备。以后要重新输入配对码才能再连接。`,
                      ok: "取消配对",
                      danger: true,
                    });
                    if (ok) d.forget(dev.device_id);
                  }}
                  onAddManual={d.addManual}
                  adding={d.adding}
                  manualError={d.manualError}
                  busy={s.busy}
                />
              )}
            </div>
            <InkFlash trigger={flashKey} enabled={prefs.flash} />
          </main>
        </div>
        <StatusBar items={status} warn={idleWarn} />
      </div>
    </div>
  );
}
