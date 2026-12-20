//! PicoLink 后端：发现、配对、会话（画面/日志长轮询、断线重连）、APP 安装、固件升级。

mod window_shape;

use picolink_core::{client, package, proto, scan, store};

use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use base64::Engine;
use bytes::Bytes;
use serde::Serialize;
use serde_json::Value;
use tauri::{AppHandle, Emitter, Manager, State};

use client::{CommitResult, DeviceClient, LinkError, PairStart};
use package::{AppPackageSummary, FirmwareSummary};
use proto::discovery::{self, Hello};
use scan::{DeviceEntry, Registry};
use store::{PairedDevice, TokenStore};

type Res<T> = Result<T, LinkError>;

pub struct AppState {
    http: reqwest::Client,
    store: Mutex<TokenStore>,
    registry: Arc<tokio::sync::Mutex<Registry>>,
    scanning: Arc<AtomicBool>,
    session: Mutex<Option<Arc<Session>>>,
    ota_running: AtomicBool,
}

pub struct Session {
    device_id: String,
    name: String,
    token: String,
    addr: Mutex<(String, u16)>,
    stopped: AtomicBool,
    online: AtomicBool,
    /// 每次（重新）连上加 1；日志循环据此从头读
    epoch: AtomicU64,
    /// 心跳发现断线时唤醒正在长轮询的循环
    lost: tokio::sync::Notify,
}

impl Session {
    fn addr(&self) -> (String, u16) {
        self.addr.lock().unwrap().clone()
    }
    fn client(&self, http: &reqwest::Client) -> DeviceClient {
        let (h, p) = self.addr();
        DeviceClient::new(http.clone(), &h, p, Some(self.token.clone()))
    }
    fn stopped(&self) -> bool {
        self.stopped.load(Ordering::SeqCst)
    }
}

// ---------------------------------------------------------------- 事件

#[derive(Clone, Serialize)]
struct LinkStatus {
    device_id: String,
    /// online / reconnecting / unauthorized / closed
    state: &'static str,
    message: String,
    host: String,
    port: u16,
}

#[derive(Clone, Serialize)]
struct FramePayload {
    id: u32,
    w: u16,
    h: u16,
    locked: bool,
    app_running: bool,
    /// 每像素 1 字节（0..15）的 base64
    data: String,
}

#[derive(Clone, Serialize)]
struct LogsPayload {
    lines: Vec<proto::LogLine>,
    dropped: u64,
    /// 设备重连过（可能重启了），日志序号从头开始
    reset: bool,
}

#[derive(Clone, Serialize)]
struct AppProgress {
    dir: String,
    file: String,
    index: usize,
    count: usize,
    sent: u64,
    total: u64,
    stage: &'static str,
}

#[derive(Clone, Serialize)]
struct OtaProgress {
    /// check / confirm / upload / apply / reboot / done / error
    stage: &'static str,
    sent: u64,
    total: u64,
    message: String,
}

fn emit_link(app: &AppHandle, s: &Session, state: &'static str, message: impl Into<String>) {
    let (host, port) = s.addr();
    let _ = app.emit("link", LinkStatus { device_id: s.device_id.clone(), state, message: message.into(), host, port });
}

fn emit_ota(app: &AppHandle, stage: &'static str, sent: u64, total: u64, message: impl Into<String>) {
    let _ = app.emit("ota-progress", OtaProgress { stage, sent, total, message: message.into() });
}

// ---------------------------------------------------------------- 工具

fn now_unix() -> u64 {
    std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0)
}

/// 配对时报给设备的电脑名字：协议 §4，只保留可打印 ASCII，其他变成 ?，最多 32 个
fn host_name() -> String {
    proto::names::pair_host_name(&gethostname::gethostname().to_string_lossy())
}

async fn device_addr(st: &AppState, device_id: &str) -> Option<(String, u16)> {
    if let Some(a) = st.registry.lock().await.addr_of(device_id) {
        return Some(a);
    }
    st.store.lock().unwrap().get(device_id).map(|d| (d.host.clone(), d.port))
}

fn current(st: &AppState) -> Res<Arc<Session>> {
    st.session.lock().unwrap().clone().ok_or_else(|| LinkError::local("还没有连接设备"))
}

fn session_client(st: &AppState) -> Res<DeviceClient> {
    Ok(current(st)?.client(&st.http))
}

async fn device_list(st: &AppState) -> Vec<DeviceEntry> {
    let reg = st.registry.lock().await;
    let store = st.store.lock().unwrap();
    let mut out: Vec<DeviceEntry> = reg
        .seen
        .values()
        .map(|s| DeviceEntry {
            device_id: s.hello.device_id.clone(),
            name: s.hello.name.clone(),
            host: s.host.clone(),
            port: s.hello.port,
            os_version: s.hello.os_version.clone(),
            build: s.hello.build.clone(),
            model: s.hello.model.clone(),
            proto: s.hello.proto,
            too_new: s.hello.too_new(),
            has_token: store.get(&s.hello.device_id).is_some(),
            online: true,
            manual: s.manual,
        })
        .collect();
    for (id, d) in store.all() {
        if !reg.seen.contains_key(id) {
            out.push(DeviceEntry {
                device_id: id.clone(),
                name: d.name.clone(),
                host: d.host.clone(),
                port: d.port,
                os_version: d.os_version.clone(),
                build: String::new(),
                model: String::new(),
                proto: discovery::PROTO,
                too_new: false,
                has_token: true,
                online: false,
                manual: false,
            });
        }
    }
    out.sort_by(|a, b| b.online.cmp(&a.online).then(a.name.cmp(&b.name)).then(a.device_id.cmp(&b.device_id)));
    out
}

// ---------------------------------------------------------------- 会话循环

/// 断线后重连：先试原地址，再试扫描到的新地址。返回 false 表示不再继续（被关闭或令牌失效）。
async fn reconnect(app: &AppHandle, sess: &Arc<Session>) -> bool {
    let st = app.state::<AppState>();
    sess.online.store(false, Ordering::SeqCst);
    emit_link(app, sess, "reconnecting", "与设备的连接断开，正在重连…");
    let mut tries = 0u32;
    loop {
        tokio::time::sleep(Duration::from_secs(2)).await;
        if sess.stopped() {
            return false;
        }
        tries += 1;
        let mut cands = vec![sess.addr()];
        if let Some(a) = st.registry.lock().await.addr_of(&sess.device_id) {
            if !cands.contains(&a) {
                cands.push(a);
            }
        }
        for (h, p) in cands {
            let c = DeviceClient::new(st.http.clone(), &h, p, Some(sess.token.clone()));
            let Ok(hello) = c.hello().await else { continue };
            if hello.device_id != sess.device_id {
                continue;
            }
            if hello.too_new() {
                emit_link(app, sess, "closed", "设备的协议版本比 PicoLink 新，请更新 PicoLink");
                return false;
            }
            if !hello.paired {
                let _ = st.store.lock().unwrap().remove(&sess.device_id);
                emit_link(app, sess, "unauthorized", "设备已不认这台电脑的令牌（可能在设备上取消了配对），请重新配对");
                return false;
            }
            *sess.addr.lock().unwrap() = (h.clone(), p);
            let _ = st.store.lock().unwrap().update_addr(&sess.device_id, &h, p, &hello.os_version);
            sess.epoch.fetch_add(1, Ordering::SeqCst);
            sess.online.store(true, Ordering::SeqCst);
            emit_link(app, sess, "online", format!("已重新连接（{h}:{p}，系统 {}）", hello.os_version));
            return true;
        }
        emit_link(app, sess, "reconnecting", format!("与设备的连接断开，正在重连…（已尝试 {tries} 次）"));
    }
}

async fn screen_loop(app: AppHandle, sess: Arc<Session>) {
    let st = app.state::<AppState>();
    let mut after = 0u32;
    let mut epoch = sess.epoch.load(Ordering::SeqCst);
    let b64 = base64::engine::general_purpose::STANDARD;
    while !sess.stopped() {
        let e = sess.epoch.load(Ordering::SeqCst);
        if e != epoch {
            epoch = e;
            after = 0; // 设备可能重启过，帧号从头开始
        }
        let c = sess.client(&st.http);
        let res = tokio::select! {
            r = c.screen(after, client::LONG_POLL_MS) => r,
            _ = sess.lost.notified() => Err(LinkError::Network { message: "心跳超时".into() }),
        };
        match res {
            Ok(Some(f)) => {
                after = f.header.frame_id;
                if sess.stopped() {
                    break;
                }
                let _ = app.emit(
                    "frame",
                    FramePayload {
                        id: f.header.frame_id,
                        w: f.header.width,
                        h: f.header.height,
                        locked: f.header.locked(),
                        app_running: f.header.app_running(),
                        data: b64.encode(&f.pixels),
                    },
                );
            }
            Ok(None) => {}
            Err(LinkError::Api { status: 401, .. }) => {
                let _ = st.store.lock().unwrap().remove(&sess.device_id);
                emit_link(&app, &sess, "unauthorized", "令牌已失效，请重新配对");
                sess.stopped.store(true, Ordering::SeqCst);
                break;
            }
            Err(LinkError::Protocol { message }) => {
                // 坏帧：丢弃，稍后再取
                let _ = app.emit("frame-error", message);
                tokio::time::sleep(Duration::from_millis(800)).await;
            }
            Err(e) if e.is_network() => {
                if !reconnect(&app, &sess).await {
                    sess.stopped.store(true, Ordering::SeqCst);
                    break;
                }
            }
            Err(_) => tokio::time::sleep(Duration::from_secs(2)).await,
        }
    }
}

async fn logs_loop(app: AppHandle, sess: Arc<Session>) {
    let st = app.state::<AppState>();
    let mut after = 0u64;
    let mut epoch = sess.epoch.load(Ordering::SeqCst);
    while !sess.stopped() {
        if !sess.online.load(Ordering::SeqCst) {
            tokio::time::sleep(Duration::from_millis(500)).await;
            continue;
        }
        let mut reset = false;
        let e = sess.epoch.load(Ordering::SeqCst);
        if e != epoch {
            epoch = e;
            after = 0;
            reset = true;
        }
        let c = sess.client(&st.http);
        let res = tokio::select! {
            r = c.logs(after, client::LONG_POLL_MS) => r,
            _ = sess.lost.notified() => Err(LinkError::Network { message: "心跳超时".into() }),
        };
        match res {
            Ok(b) => {
                if b.next < after {
                    // 协议 §4：after 大于设备最新序号时按 0 处理（设备重启过），这一批就是从头给的
                    reset = true;
                }
                after = b.next;
                if !b.lines.is_empty() || b.dropped > 0 || reset {
                    let _ = app.emit("logs", LogsPayload { lines: b.lines, dropped: b.dropped, reset });
                }
            }
            Err(_) => tokio::time::sleep(Duration::from_secs(1)).await,
        }
    }
}

/// 心跳：每 3 秒 GET /hello，连续 2 次失败就判定断线，打断长轮询，交给画面循环重连。
async fn heartbeat_loop(app: AppHandle, sess: Arc<Session>) {
    let st = app.state::<AppState>();
    let mut fails = 0u32;
    while !sess.stopped() {
        tokio::time::sleep(Duration::from_secs(3)).await;
        if !sess.online.load(Ordering::SeqCst) {
            fails = 0;
            continue;
        }
        match sess.client(&st.http).hello().await {
            Ok(_) => fails = 0,
            Err(e) if e.is_network() => {
                fails += 1;
                if fails >= 2 {
                    fails = 0;
                    sess.lost.notify_waiters();
                }
            }
            Err(_) => fails = 0, // 设备回了错误码（比如 409 busy）说明它还在
        }
    }
}

// ---------------------------------------------------------------- 命令：发现与配对

#[tauri::command]
async fn list_devices(st: State<'_, AppState>) -> Res<Vec<DeviceEntry>> {
    Ok(device_list(&st).await)
}

#[tauri::command]
fn set_scanning(st: State<'_, AppState>, on: bool) {
    st.scanning.store(on, Ordering::SeqCst);
}

#[tauri::command]
fn local_host_name() -> String {
    host_name()
}

/// 手动输入 IP（可带端口）：GET /hello，成功就加进列表。
#[tauri::command]
async fn add_manual(app: AppHandle, st: State<'_, AppState>, addr: String) -> Res<DeviceEntry> {
    let (host, port) =
        discovery::parse_manual_addr(&addr).ok_or_else(|| LinkError::local("地址格式不对，例如 192.168.1.23 或 192.168.1.23:7880"))?;
    let c = DeviceClient::new(st.http.clone(), &host, port, None);
    let hello = c.hello().await?;
    st.registry.lock().await.upsert(hello.clone(), host.clone(), true);
    let list = device_list(&st).await;
    let _ = app.emit("devices", &list);
    list.into_iter()
        .find(|d| d.device_id == hello.device_id)
        .ok_or_else(|| LinkError::local("添加失败"))
}

async fn hello_of(st: &AppState, device_id: &str) -> Res<(Hello, String, u16)> {
    let (h, p) = device_addr(st, device_id).await.ok_or_else(|| LinkError::local("找不到这台设备的地址"))?;
    let token = st.store.lock().unwrap().get(device_id).map(|d| d.token.clone());
    let hello = DeviceClient::new(st.http.clone(), &h, p, token).hello().await?;
    if hello.device_id != device_id {
        return Err(LinkError::local("这个地址上现在是另一台设备，请重新扫描"));
    }
    if hello.too_new() {
        return Err(LinkError::local(format!("设备的协议版本是 {}，比 PicoLink 支持的新，请更新 PicoLink", hello.proto)));
    }
    Ok((hello, h, p))
}

#[tauri::command]
async fn pair_start(st: State<'_, AppState>, device_id: String) -> Res<PairStart> {
    let (_, h, p) = hello_of(&st, &device_id).await?;
    DeviceClient::new(st.http.clone(), &h, p, None).pair_request(&host_name()).await
}

#[tauri::command]
async fn pair_finish(app: AppHandle, st: State<'_, AppState>, device_id: String, pair_id: String, code: String) -> Res<()> {
    let (hello, h, p) = hello_of(&st, &device_id).await?;
    let token = DeviceClient::new(st.http.clone(), &h, p, None).pair_confirm(&pair_id, code.trim()).await?;
    st.store
        .lock()
        .unwrap()
        .put(
            &device_id,
            PairedDevice { token, name: hello.name, host: h, port: p, os_version: hello.os_version, paired_at: now_unix() },
        )
        .map_err(|e| LinkError::local(format!("令牌保存失败：{e}")))?;
    let list = device_list(&st).await;
    let _ = app.emit("devices", &list);
    Ok(())
}

/// 取消配对：先尽量通知设备（DELETE /pair），再删本地令牌。
#[tauri::command]
async fn forget_device(app: AppHandle, st: State<'_, AppState>, device_id: String) -> Res<bool> {
    let saved = st.store.lock().unwrap().get(&device_id).cloned();
    let mut remote_ok = false;
    if let Some(d) = saved {
        let (h, p) = device_addr(&st, &device_id).await.unwrap_or((d.host.clone(), d.port));
        remote_ok = DeviceClient::new(st.http.clone(), &h, p, Some(d.token)).unpair().await.is_ok();
    }
    if let Some(s) = st.session.lock().unwrap().take_if(|s| s.device_id == device_id) {
        s.stopped.store(true, Ordering::SeqCst);
    }
    st.store.lock().unwrap().remove(&device_id).map_err(|e| LinkError::local(e.to_string()))?;
    let list = device_list(&st).await;
    let _ = app.emit("devices", &list);
    Ok(remote_ok)
}

// ---------------------------------------------------------------- 命令：会话

#[derive(Serialize)]
struct Connected {
    device_id: String,
    name: String,
    host: String,
    port: u16,
    hello: Hello,
    info: Value,
}

#[tauri::command]
async fn connect(app: AppHandle, st: State<'_, AppState>, device_id: String) -> Res<Connected> {
    let saved = st.store.lock().unwrap().get(&device_id).cloned();
    let Some(saved) = saved else {
        return Err(LinkError::Api { status: 401, code: "unauthorized".into(), message: "这台设备还没有配对".into() });
    };
    let (hello, h, p) = hello_of(&st, &device_id).await?;
    let c = DeviceClient::new(st.http.clone(), &h, p, Some(saved.token.clone()));
    let info = match c.info().await {
        Ok(v) => v,
        Err(e) => {
            if let LinkError::Api { status: 401, .. } = e {
                let _ = st.store.lock().unwrap().remove(&device_id);
            }
            return Err(e);
        }
    };
    let _ = st.store.lock().unwrap().update_addr(&device_id, &h, p, &hello.os_version);
    let sess = Arc::new(Session {
        device_id: device_id.clone(),
        name: hello.name.clone(),
        token: saved.token,
        addr: Mutex::new((h.clone(), p)),
        stopped: AtomicBool::new(false),
        online: AtomicBool::new(true),
        epoch: AtomicU64::new(0),
        lost: tokio::sync::Notify::new(),
    });
    if let Some(old) = st.session.lock().unwrap().replace(sess.clone()) {
        old.stopped.store(true, Ordering::SeqCst);
    }
    tauri::async_runtime::spawn(screen_loop(app.clone(), sess.clone()));
    tauri::async_runtime::spawn(logs_loop(app.clone(), sess.clone()));
    tauri::async_runtime::spawn(heartbeat_loop(app.clone(), sess.clone()));
    emit_link(&app, &sess, "online", format!("已连接 {}", sess.name));
    Ok(Connected { device_id, name: hello.name.clone(), host: h, port: p, hello, info })
}

#[tauri::command]
fn disconnect(st: State<'_, AppState>) {
    if let Some(s) = st.session.lock().unwrap().take() {
        s.stopped.store(true, Ordering::SeqCst);
    }
}

#[tauri::command]
async fn get_info(st: State<'_, AppState>) -> Res<Value> {
    session_client(&st)?.info().await
}

#[tauri::command]
async fn send_key(st: State<'_, AppState>, key: String, long: bool) -> Res<()> {
    if !matches!(key.as_str(), "left" | "middle" | "right") {
        return Err(LinkError::local("未知按键"));
    }
    session_client(&st)?.input_key(&key, long).await
}

#[tauri::command]
async fn send_tap(st: State<'_, AppState>, x: u32, y: u32) -> Res<()> {
    session_client(&st)?.input_tap(x, y).await
}

#[tauri::command]
async fn reboot_device(st: State<'_, AppState>) -> Res<()> {
    session_client(&st)?.reboot().await
}

// ---------------------------------------------------------------- 命令：APP

#[tauri::command]
async fn list_apps(st: State<'_, AppState>) -> Res<Value> {
    session_client(&st)?.apps().await
}

/// 图标：96x96、每字节两像素（偶数 x 在低半字节）。返回展开后的 9216 字节灰度（0..15）的 base64。
#[tauri::command]
async fn app_icon(st: State<'_, AppState>, dir: String) -> Res<Option<String>> {
    if !proto::names::dir_valid(&dir) {
        return Ok(None);
    }
    let Some(raw) = session_client(&st)?.app_icon(&dir).await? else { return Ok(None) };
    if raw.len() != 4608 {
        return Ok(None);
    }
    let mut px = Vec::with_capacity(9216);
    for b in raw {
        px.push(b & 0x0F);
        px.push(b >> 4);
    }
    Ok(Some(base64::engine::general_purpose::STANDARD.encode(px)))
}

#[tauri::command]
async fn inspect_app(path: String) -> Res<AppPackageSummary> {
    let p = PathBuf::from(path);
    tauri::async_runtime::spawn_blocking(move || package::load_app(&p).map(|pkg| AppPackageSummary::from(&pkg)))
        .await
        .map_err(|e| LinkError::local(e.to_string()))?
}

#[tauri::command]
async fn install_app(app: AppHandle, st: State<'_, AppState>, path: String) -> Res<CommitResult> {
    let p = PathBuf::from(path);
    let pkg = tauri::async_runtime::spawn_blocking(move || package::load_app(&p))
        .await
        .map_err(|e| LinkError::local(e.to_string()))??;
    let c = session_client(&st)?;
    let total = pkg.total_bytes();
    let count = pkg.files.len();
    let mut sent = 0u64;
    for (i, (path, data)) in pkg.files.iter().enumerate() {
        let _ = app.emit(
            "app-progress",
            AppProgress { dir: pkg.dir.clone(), file: path.clone(), index: i, count, sent, total, stage: "upload" },
        );
        if let Err(e) = c.stage_file(&pkg.dir, path, data.clone()).await {
            let _ = c.discard_stage(&pkg.dir).await;
            return Err(e);
        }
        sent += data.len() as u64;
    }
    let _ = app.emit(
        "app-progress",
        AppProgress { dir: pkg.dir.clone(), file: String::new(), index: count, count, sent, total, stage: "commit" },
    );
    match c.commit_app(&pkg.dir).await {
        Ok(r) => Ok(r),
        Err(e) => {
            let _ = c.discard_stage(&pkg.dir).await;
            Err(e)
        }
    }
}

#[tauri::command]
async fn uninstall_app(st: State<'_, AppState>, dir: String, with_data: Option<bool>) -> Res<()> {
    check_dir(&dir)?;
    session_client(&st)?.delete_app(&dir, with_data.unwrap_or(false)).await
}

fn check_dir(dir: &str) -> Res<()> {
    if proto::names::dir_valid(dir) {
        Ok(())
    } else {
        Err(LinkError::local(format!("APP 目录名 “{dir}” 不合协议规则（小写字母、数字、. _ -，3–64 个字符）")))
    }
}

#[tauri::command]
async fn launch_app(st: State<'_, AppState>, dir: String) -> Res<()> {
    check_dir(&dir)?;
    session_client(&st)?.launch_app(&dir).await
}

#[tauri::command]
async fn stop_app(st: State<'_, AppState>) -> Res<bool> {
    session_client(&st)?.stop_app().await
}

#[tauri::command]
async fn enable_app(st: State<'_, AppState>, dir: String) -> Res<()> {
    check_dir(&dir)?;
    session_client(&st)?.enable_app(&dir).await
}

// ---------------------------------------------------------------- 命令：日志

#[tauri::command]
async fn events_log(st: State<'_, AppState>, old: bool) -> Res<String> {
    session_client(&st)?.events_log(old).await
}

#[tauri::command]
async fn save_text_file(path: String, text: String) -> Res<()> {
    tokio::fs::write(&path, text).await.map_err(|e| LinkError::local(format!("保存失败：{e}")))
}

// ---------------------------------------------------------------- 命令：固件

#[tauri::command]
async fn inspect_firmware(path: String) -> Res<FirmwareSummary> {
    let p = PathBuf::from(path);
    tauri::async_runtime::spawn_blocking(move || package::load_firmware(&p).map(|(s, _)| s))
        .await
        .map_err(|e| LinkError::local(e.to_string()))?
}

#[derive(Serialize)]
struct OtaResult {
    before_version: String,
    before_build: String,
    after_version: String,
    after_build: String,
    expected_build: String,
    /// 镜像头里的版本（esp_app_desc.version），升级后 os_version 应等于它
    expected_version: String,
    /// 协议（2026-12-20）：build 变了，并且 os_version 等于镜像里的 version
    changed: bool,
}

struct OtaGuard<'a>(&'a AtomicBool);
impl Drop for OtaGuard<'_> {
    fn drop(&mut self) {
        self.0.store(false, Ordering::SeqCst);
    }
}

#[tauri::command]
async fn ota_run(app: AppHandle, st: State<'_, AppState>, path: String) -> Res<OtaResult> {
    if st.ota_running.swap(true, Ordering::SeqCst) {
        return Err(LinkError::local("已经有一个升级在进行"));
    }
    let _guard = OtaGuard(&st.ota_running);
    let result = ota_inner(&app, &st, path).await;
    if let Err(e) = &result {
        emit_ota(&app, "error", 0, 0, e.to_string());
    }
    result
}

async fn ota_inner(app: &AppHandle, st: &AppState, path: String) -> Res<OtaResult> {
    let p = PathBuf::from(path);
    emit_ota(app, "check", 0, 0, "正在读取镜像并计算 SHA-256…");
    let (fw, data) = tauri::async_runtime::spawn_blocking(move || package::load_firmware(&p))
        .await
        .map_err(|e| LinkError::local(e.to_string()))??;
    let sess = current(st)?;
    let c = sess.client(&st.http);
    let before = c.hello().await?;
    let version = if fw.info.version.is_empty() { fw.build_id.clone() } else { fw.info.version.clone() };
    emit_ota(app, "confirm", 0, fw.size, format!("请在设备上确认升级到 {version}（60 秒内）"));
    let ota_id = c.ota_begin(fw.size, &fw.sha256, &version).await?;

    emit_ota(app, "upload", 0, fw.size, "正在上传镜像…");
    let a2 = app.clone();
    let last = Arc::new(Mutex::new(Instant::now() - Duration::from_secs(1)));
    let upload = c
        .ota_upload(&ota_id, Bytes::from(data), move |sent, total| {
            let mut l = last.lock().unwrap();
            if sent == total || l.elapsed() >= Duration::from_millis(100) {
                *l = Instant::now();
                // 进度按“交给网络栈的字节”算，到 100% 时设备可能还在写入和校验
                let msg = if sent == total { "镜像已全部发出，等待设备写完并校验…" } else { "正在上传镜像…" };
                emit_ota(&a2, "upload", sent, total, msg);
            }
        })
        .await;
    if let Err(e) = upload {
        let _ = c.ota_abort(&ota_id).await; // 设备上多半已经作废，这里只是尽力
        return Err(e);
    }

    emit_ota(app, "apply", fw.size, fw.size, "镜像已通过设备校验，正在让设备切换到新固件…");
    c.ota_apply(&ota_id).await?;

    emit_ota(app, "reboot", fw.size, fw.size, "设备正在重启，等待重新连接…");
    let t0 = Instant::now();
    let mut went_down = false;
    let after = loop {
        if t0.elapsed() > Duration::from_secs(150) {
            return Err(LinkError::local("设备 150 秒内没有重新上线，请检查设备屏幕"));
        }
        tokio::time::sleep(Duration::from_millis(1500)).await;
        let mut cands = vec![sess.addr()];
        if let Some(a) = st.registry.lock().await.addr_of(&sess.device_id) {
            if !cands.contains(&a) {
                cands.push(a);
            }
        }
        let mut got = None;
        for (h, p) in cands {
            if let Ok(hl) = DeviceClient::new(st.http.clone(), &h, p, Some(sess.token.clone())).hello().await {
                if hl.device_id == sess.device_id {
                    got = Some(hl);
                    break;
                }
            }
        }
        match got {
            None => went_down = true,
            Some(hl) if went_down || hl.build != before.build || t0.elapsed() > Duration::from_secs(20) => break hl,
            Some(_) => {} // 还没开始重启
        }
    };
    let changed = proto::image::ota_succeeded(&before.build, &after.build, &after.os_version, &fw.info.version);
    let msg = if changed {
        format!("升级完成：{} → {}（build {} → {}）", before.os_version, after.os_version, before.build, after.build)
    } else if after.build == before.build {
        format!(
            "设备已重新上线，但固件没有变（还是 {} / build {}）。可能升级失败或已自动退回原来的固件",
            after.os_version, after.build
        )
    } else {
        format!(
            "设备已重新上线，build 变了（{} → {}），但版本是 “{}”，不是镜像里的 “{}”。请检查设备上实际运行的固件",
            before.build, after.build, after.os_version, fw.info.version
        )
    };
    emit_ota(app, "done", fw.size, fw.size, msg);
    Ok(OtaResult {
        before_version: before.os_version,
        before_build: before.build,
        after_version: after.os_version,
        after_build: after.build,
        expected_build: fw.build_id,
        expected_version: fw.info.version.clone(),
        changed,
    })
}

// ---------------------------------------------------------------- 启动

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .setup(|app| {
            let cfg = app.path().app_config_dir().ok().map(|d| d.join("tokens.json"));
            let state = AppState {
                http: client::http_client(),
                store: Mutex::new(TokenStore::load(cfg)),
                registry: Arc::new(tokio::sync::Mutex::new(Registry::default())),
                scanning: Arc::new(AtomicBool::new(true)),
                session: Mutex::new(None),
                ota_running: AtomicBool::new(false),
            };
            let registry = state.registry.clone();
            let scanning = state.scanning.clone();
            app.manage(state);
            let handle = app.handle().clone();
            tauri::async_runtime::spawn(scan::run(
                registry,
                discovery::UDP_PORT,
                move || scanning.load(Ordering::SeqCst),
                move || {
                    let h = handle.clone();
                    tauri::async_runtime::spawn(async move {
                        let st = h.state::<AppState>();
                        let list = device_list(&st).await;
                        let _ = h.emit("devices", list);
                    });
                },
            ));
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            list_devices,
            set_scanning,
            local_host_name,
            add_manual,
            pair_start,
            pair_finish,
            forget_device,
            connect,
            disconnect,
            get_info,
            send_key,
            send_tap,
            reboot_device,
            list_apps,
            app_icon,
            inspect_app,
            install_app,
            uninstall_app,
            launch_app,
            stop_app,
            enable_app,
            events_log,
            save_text_file,
            inspect_firmware,
            ota_run,
            window_shape::set_window_shape
        ])
        .run(tauri::generate_context!())
        .expect("PicoLink 启动失败");
}
