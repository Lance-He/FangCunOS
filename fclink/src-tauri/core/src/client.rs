//! 协议 v1 的 HTTP 客户端（不依赖 Tauri）。

use std::sync::Arc;
use std::time::Duration;

use bytes::Bytes;
use reqwest::{header, Method, RequestBuilder, Response, StatusCode};
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};

use crate::proto::{self, discovery, frame, ErrorBody, LogBatch};

/// 发给界面的错误。`kind`：network（连不上/超时）、api（设备回了错误码）、protocol（内容不合协议）、local（本机文件等）
#[derive(Debug, Clone, Serialize, thiserror::Error)]
#[serde(tag = "kind", rename_all = "snake_case")]
pub enum LinkError {
    #[error("{message}")]
    Network { message: String },
    #[error("{message}")]
    Api { status: u16, code: String, message: String },
    #[error("{message}")]
    Protocol { message: String },
    #[error("{message}")]
    Local { message: String },
}

impl LinkError {
    pub fn local(m: impl Into<String>) -> Self {
        LinkError::Local { message: m.into() }
    }
    pub fn protocol(m: impl Into<String>) -> Self {
        LinkError::Protocol { message: m.into() }
    }
    pub fn is_network(&self) -> bool {
        matches!(self, LinkError::Network { .. })
    }
    pub fn code(&self) -> Option<&str> {
        match self {
            LinkError::Api { code, .. } => Some(code),
            _ => None,
        }
    }
}

fn net_err(e: reqwest::Error) -> LinkError {
    let message = if e.is_timeout() {
        "设备没有响应（超时）".to_string()
    } else if e.is_connect() {
        "连不上设备，请确认设备开着“电脑连接”并在同一个局域网".to_string()
    } else {
        format!("网络错误：{e}")
    };
    LinkError::Network { message }
}

/// 上传时连接被重置（协议 §4：请求体超限时设备可能直接关连接），按 413 处理
fn upload_err(e: reqwest::Error) -> LinkError {
    if e.is_connect() || e.is_timeout() {
        return net_err(e);
    }
    LinkError::Api {
        status: 413,
        code: "too_large".into(),
        message: "上传时连接被设备关闭：按协议视为请求体超过上限（413），也可能是网络中断".into(),
    }
}

/// 给某个接口的特定错误换上说清楚上下文的中文；设备自己的 message 附在后面。
fn explain<T>(r: Result<T, LinkError>, status: u16, code: &str, text: &str) -> Result<T, LinkError> {
    match r {
        Err(LinkError::Api { status: s, code: c, message }) if s == status && c == code => {
            let generic = message.is_empty() || message == proto::error_text(&c);
            let message = if generic { text.to_string() } else { format!("{text}（设备说明：{message}）") };
            Err(LinkError::Api { status: s, code: c, message })
        }
        other => other,
    }
}

pub const NORMAL_TIMEOUT: Duration = Duration::from_secs(10);
/// 长轮询的 wait（毫秒），取协议上限 15000
pub const LONG_POLL_MS: u32 = 15_000;
/// 长轮询的超时 = wait + 这么多；超时就当断线
pub const LONG_POLL_GRACE: Duration = Duration::from_secs(5);
/// 协议 §4：设备的工作线程都在忙时回 409 busy，GET 请求稍后重试
const BUSY_RETRIES: [u64; 3] = [300, 700, 1500];
/// 远程输入时设备的输入队列满也回 409 busy（2026-12-20 定），只短暂重试一次
const INPUT_RETRIES: [u64; 1] = [300];
/// ota/begin 最多挂 60 秒等用户在设备上确认
pub const OTA_BEGIN_TIMEOUT: Duration = Duration::from_secs(75);
pub const UPLOAD_TIMEOUT: Duration = Duration::from_secs(600);

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PairStart {
    pub pair_id: String,
    pub expires_in: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CommitResult {
    pub runnable: bool,
    #[serde(default)]
    pub reason: String,
}

#[derive(Clone)]
pub struct DeviceClient {
    http: reqwest::Client,
    base: String,
    token: Option<String>,
}

pub fn http_client() -> reqwest::Client {
    reqwest::Client::builder()
        .connect_timeout(Duration::from_secs(3))
        .pool_max_idle_per_host(0) // 设备每次都 Connection: close
        .no_proxy()
        .build()
        .expect("http client")
}

impl DeviceClient {
    pub fn new(http: reqwest::Client, host: &str, port: u16, token: Option<String>) -> Self {
        DeviceClient { http, base: format!("http://{host}:{port}/api/v1"), token }
    }

    pub fn with_token(&self, token: Option<String>) -> Self {
        DeviceClient { token, ..self.clone() }
    }

    fn req(&self, method: Method, path: &str, timeout: Duration) -> RequestBuilder {
        let mut r = self.http.request(method, format!("{}/{}", self.base, path)).timeout(timeout);
        if let Some(t) = &self.token {
            r = r.bearer_auth(t);
        }
        r
    }

    /// GET 遇到 409 busy 按 BUSY_RETRIES 重试；其他方法不重试（有副作用）。
    async fn send(&self, r: RequestBuilder) -> Result<Response, LinkError> {
        self.send_inner(r, false, None).await
    }

    async fn send_upload(&self, r: RequestBuilder) -> Result<Response, LinkError> {
        self.send_inner(r, true, Some(&[])).await
    }

    /// `retries`：409 busy 时每次重试前等多少毫秒；None = GET 用 BUSY_RETRIES，其他不重试。
    async fn send_inner(&self, r: RequestBuilder, upload: bool, retries: Option<&[u64]>) -> Result<Response, LinkError> {
        let req = r.build().map_err(|e| LinkError::local(format!("请求构造失败：{e}")))?;
        let retries: &[u64] = match retries {
            Some(r) => r,
            None if req.method() == Method::GET => &BUSY_RETRIES,
            None => &[],
        };
        let mut attempt = 0;
        let mut next = Some(req);
        loop {
            let this = next.take().expect("request");
            next = if retries.is_empty() { None } else { this.try_clone() };
            let resp = self.http.execute(this).await.map_err(if upload { upload_err } else { net_err })?;
            match Self::check(resp).await {
                Err(LinkError::Api { status: 409, ref code, .. })
                    if code == "busy" && next.is_some() && attempt < retries.len() =>
                {
                    tokio::time::sleep(Duration::from_millis(retries[attempt])).await;
                    attempt += 1;
                }
                other => return other,
            }
        }
    }

    async fn check(resp: Response) -> Result<Response, LinkError> {
        let status = resp.status();
        if status.is_success() {
            return Ok(resp);
        }
        let body = resp.bytes().await.unwrap_or_default();
        Err(match serde_json::from_slice::<ErrorBody>(&body) {
            Ok(e) => {
                let message = if e.message.is_empty() { proto::error_text(&e.error).to_string() } else { e.message };
                LinkError::Api { status: status.as_u16(), code: e.error, message }
            }
            Err(_) => LinkError::Api {
                status: status.as_u16(),
                code: "http".into(),
                message: format!("设备返回 HTTP {}", status.as_u16()),
            },
        })
    }

    async fn json(&self, r: RequestBuilder) -> Result<Value, LinkError> {
        Self::json_of(self.send(r).await?).await
    }

    async fn json_of(resp: Response) -> Result<Value, LinkError> {
        let v: Value = resp.json().await.map_err(|e| LinkError::protocol(format!("响应不是合法 JSON：{e}")))?;
        if v.get("ok") != Some(&Value::Bool(true)) {
            return Err(LinkError::protocol("成功响应里缺少 \"ok\": true"));
        }
        Ok(v)
    }

    fn field<T: for<'de> Deserialize<'de>>(v: Value) -> Result<T, LinkError> {
        serde_json::from_value(v).map_err(|e| LinkError::protocol(format!("响应字段不对：{e}")))
    }

    // ---- 3.1 hello
    pub async fn hello(&self) -> Result<discovery::Hello, LinkError> {
        let resp = self.send(self.req(Method::GET, "hello", Duration::from_secs(4))).await?;
        let body = resp.bytes().await.map_err(net_err)?;
        discovery::parse_hello(&body).map_err(|e| LinkError::protocol(e.to_string()))
    }

    // ---- 3.2 配对
    /// `host_name` 会先按协议 §4 处理成可打印 ASCII（最多 32 个）
    pub async fn pair_request(&self, host_name: &str) -> Result<PairStart, LinkError> {
        let host = proto::names::pair_host_name(host_name);
        let v = self.json(self.req(Method::POST, "pair/request", NORMAL_TIMEOUT).json(&json!({"host": host}))).await?;
        Self::field(v)
    }

    pub async fn pair_confirm(&self, pair_id: &str, code: &str) -> Result<String, LinkError> {
        let v = self
            .json(self.req(Method::POST, "pair/confirm", NORMAL_TIMEOUT).json(&json!({"pair_id": pair_id, "code": code})))
            .await?;
        let t = v.get("token").and_then(Value::as_str).unwrap_or_default().to_string();
        if t.len() != 32 || !t.bytes().all(|c| c.is_ascii_hexdigit()) {
            return Err(LinkError::protocol("设备给的令牌格式不对"));
        }
        Ok(t)
    }

    pub async fn unpair(&self) -> Result<(), LinkError> {
        self.json(self.req(Method::DELETE, "pair", NORMAL_TIMEOUT)).await.map(|_| ())
    }

    // ---- 3.3 info
    pub async fn info(&self) -> Result<Value, LinkError> {
        self.json(self.req(Method::GET, "info", NORMAL_TIMEOUT)).await
    }

    // ---- 3.4 画面。None = 204（等到 wait 也没有新帧）
    pub async fn screen(&self, after: u32, wait_ms: u32) -> Result<Option<frame::Frame>, LinkError> {
        let wait_ms = wait_ms.min(15_000);
        let timeout = Duration::from_millis(u64::from(wait_ms)) + LONG_POLL_GRACE;
        let resp = self.send(self.req(Method::GET, &format!("screen?after={after}&wait={wait_ms}"), timeout)).await?;
        if resp.status() == StatusCode::NO_CONTENT {
            return Ok(None);
        }
        let body = resp.bytes().await.map_err(net_err)?;
        frame::parse_frame(&body).map(Some).map_err(|e| LinkError::protocol(format!("坏帧，已丢弃：{e}")))
    }

    // ---- 3.5 输入
    pub async fn input_key(&self, key: &str, long: bool) -> Result<(), LinkError> {
        self.input(json!({"kind": "key", "key": key, "long": long})).await
    }

    pub async fn input_tap(&self, x: u32, y: u32) -> Result<(), LinkError> {
        self.input(json!({"kind": "tap", "x": x, "y": y})).await
    }

    async fn input(&self, b: Value) -> Result<(), LinkError> {
        let r = self.req(Method::POST, "input", NORMAL_TIMEOUT).json(&b);
        let resp = self.send_inner(r, false, Some(&INPUT_RETRIES)).await;
        let resp = explain(resp, 409, "busy", "设备的输入队列满了，这一下没有送到，请稍后再按");
        Self::json_of(resp?).await.map(|_| ())
    }

    // ---- 3.6 APP
    pub async fn apps(&self) -> Result<Value, LinkError> {
        self.json(self.req(Method::GET, "apps", NORMAL_TIMEOUT)).await
    }

    pub async fn app_icon(&self, dir: &str) -> Result<Option<Vec<u8>>, LinkError> {
        match self.send(self.req(Method::GET, &format!("apps/{dir}/icon"), NORMAL_TIMEOUT)).await {
            Ok(r) => Ok(Some(r.bytes().await.map_err(net_err)?.to_vec())),
            Err(e) if e.code() == Some("not_found") => Ok(None),
            Err(e) => Err(e),
        }
    }

    pub async fn stage_file(&self, dir: &str, path: &str, data: Vec<u8>) -> Result<u64, LinkError> {
        let r = self
            .req(Method::PUT, &format!("apps/{dir}/stage/{path}"), Duration::from_secs(120))
            .header(header::CONTENT_TYPE, "application/octet-stream")
            .body(data);
        let resp = explain(self.send_upload(r).await, 409, "busy", "另一台电脑正在往这个 APP 目录传文件，请等它完成（或 10 分钟后暂存自动清掉）再装");
        let v = Self::json_of(resp?).await?;
        Ok(v.get("bytes").and_then(Value::as_u64).unwrap_or(0))
    }

    /// 协议：没暂存过回 404；manifest 不合法回 422；合法但这版固件跑不了回 200 + runnable=false。
    pub async fn commit_app(&self, dir: &str) -> Result<CommitResult, LinkError> {
        let resp = self.send(self.req(Method::POST, &format!("apps/{dir}/commit"), Duration::from_secs(60))).await;
        let resp = explain(resp, 404, "not_found", "设备上没有这个 APP 的暂存文件（可能超过 10 分钟被清掉了），请重新安装");
        let resp = explain(resp, 422, "invalid", "设备检查 manifest.json 没通过");
        Self::field(Self::json_of(resp?).await?)
    }

    pub async fn discard_stage(&self, dir: &str) -> Result<(), LinkError> {
        self.json(self.req(Method::DELETE, &format!("apps/{dir}/stage"), NORMAL_TIMEOUT)).await.map(|_| ())
    }

    /// 卸载。`with_data`：同时删除这个应用的数据目录（M5，协议 §3.6.1 的 `?data=1`；旧固件会忽略这个参数）。
    pub async fn delete_app(&self, dir: &str, with_data: bool) -> Result<(), LinkError> {
        let path = if with_data { format!("apps/{dir}?data=1") } else { format!("apps/{dir}") };
        let r = self.json(self.req(Method::DELETE, &path, Duration::from_secs(30))).await;
        explain(r, 409, "busy", "这个 APP 正在运行，先停止再卸载").map(|_| ())
    }

    // ---- 3.6.1 M5：启动、停止、重新启用（固件 0.5.0 起；旧固件对这些路径回 404）

    /// 启动应用；返回时应用已在运行。
    pub async fn launch_app(&self, dir: &str) -> Result<(), LinkError> {
        // 设备要先请正在运行的应用退出（最多 3 秒）再启动，超时放宽
        let r = self.json(self.req(Method::POST, &format!("apps/{dir}/launch"), Duration::from_secs(20))).await;
        let r = explain(r, 404, "not_found", "设备上没有这个 APP；也可能是设备固件太旧（0.5.0 起才能远程启动）");
        let r = explain(r, 409, "locked", "设备锁屏中，请先在设备上解锁");
        let r = explain(r, 409, "busy", "正在运行的 APP 3 秒内没有退出，没能启动");
        explain(r, 422, "invalid", "这个 APP 现在不能启动").map(|_| ())
    }

    /// 停止正在运行的应用。返回是否真的停了一个（没有应用在运行时为 false）。
    pub async fn stop_app(&self) -> Result<bool, LinkError> {
        let r = self.json(self.req(Method::POST, "apps/stop", Duration::from_secs(20))).await;
        let r = explain(r, 404, "not_found", "设备固件太旧，不支持远程停止 APP（0.5.0 起）");
        let r = explain(r, 409, "locked", "设备锁屏中，请先在设备上解锁");
        let v = explain(r, 409, "busy", "APP 3 秒内没有退出")?;
        Ok(v.get("stopped").and_then(Value::as_bool).unwrap_or(false))
    }

    /// 重新启用被崩溃防护停用的应用（不会立刻启动）。
    pub async fn enable_app(&self, dir: &str) -> Result<(), LinkError> {
        let r = self.json(self.req(Method::POST, &format!("apps/{dir}/enable"), NORMAL_TIMEOUT)).await;
        explain(r, 404, "not_found", "设备上没有这个 APP；也可能是设备固件太旧（0.5.0 起才能远程重新启用）").map(|_| ())
    }

    // ---- 3.7 日志
    pub async fn logs(&self, after: u64, wait_ms: u32) -> Result<LogBatch, LinkError> {
        let wait_ms = wait_ms.min(15_000);
        let timeout = Duration::from_millis(u64::from(wait_ms)) + LONG_POLL_GRACE;
        let v = self.json(self.req(Method::GET, &format!("logs?after={after}&wait={wait_ms}"), timeout)).await?;
        Self::field(v)
    }

    pub async fn events_log(&self, old: bool) -> Result<String, LinkError> {
        let path = if old { "logs/events?old=1" } else { "logs/events" };
        let r = self.send(self.req(Method::GET, path, Duration::from_secs(30))).await?;
        let b = r.bytes().await.map_err(net_err)?;
        Ok(String::from_utf8_lossy(&b).into_owned())
    }

    // ---- 3.8 OTA
    pub async fn ota_begin(&self, size: u64, sha256: &str, version: &str) -> Result<String, LinkError> {
        let b = json!({"size": size, "sha256": sha256, "version": version});
        let v = self.json(self.req(Method::POST, "ota/begin", OTA_BEGIN_TIMEOUT).json(&b)).await?;
        v.get("ota_id")
            .and_then(Value::as_str)
            .map(str::to_string)
            .ok_or_else(|| LinkError::protocol("ota/begin 的响应没有 ota_id"))
    }

    /// 流式上传整个镜像；`progress(sent, total)` 每 32 KB 调一次。
    pub async fn ota_upload<F>(&self, ota_id: &str, image: Bytes, progress: F) -> Result<(), LinkError>
    where
        F: Fn(u64, u64) + Send + Sync + 'static,
    {
        const CHUNK: usize = 32 * 1024;
        let total = image.len() as u64;
        let progress = Arc::new(progress);
        let chunks: Vec<Bytes> = (0..image.len()).step_by(CHUNK).map(|o| image.slice(o..(o + CHUNK).min(image.len()))).collect();
        let p = progress.clone();
        let mut sent = 0u64;
        let stream = futures_util::stream::iter(chunks.into_iter().map(move |c| {
            sent += c.len() as u64;
            p(sent, total);
            Ok::<Bytes, std::io::Error>(c)
        }));
        let r = self
            .req(Method::PUT, &format!("ota/{ota_id}"), UPLOAD_TIMEOUT)
            .header(header::CONTENT_TYPE, "application/octet-stream")
            .header(header::CONTENT_LENGTH, total) // 协议要求 Content-Length = size（不能用分块传输）
            .body(reqwest::Body::wrap_stream(stream));
        let resp = explain(self.send_upload(r).await, 400, "bad_request", "设备收到的长度和开始升级时报的大小不一致，这次升级已作废");
        let resp = explain(resp, 422, "invalid", "设备校验镜像没通过，这次升级已作废");
        Self::json_of(resp?).await.map(|_| ())
    }

    pub async fn ota_apply(&self, ota_id: &str) -> Result<(), LinkError> {
        let resp = self.send(self.req(Method::POST, &format!("ota/{ota_id}/apply"), NORMAL_TIMEOUT)).await;
        let resp = explain(resp, 409, "busy", "镜像还没在设备上校验通过，不能切换");
        Self::json_of(resp?).await.map(|_| ())
    }

    pub async fn ota_abort(&self, ota_id: &str) -> Result<(), LinkError> {
        self.json(self.req(Method::DELETE, &format!("ota/{ota_id}"), NORMAL_TIMEOUT)).await.map(|_| ())
    }

    // ---- 3.9
    pub async fn reboot(&self) -> Result<(), LinkError> {
        self.json(self.req(Method::POST, "reboot", NORMAL_TIMEOUT)).await.map(|_| ())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn api(status: u16, code: &str, message: &str) -> Result<(), LinkError> {
        Err(LinkError::Api { status, code: code.into(), message: message.into() })
    }

    fn msg(r: Result<(), LinkError>) -> String {
        match r {
            Err(LinkError::Api { message, .. }) => message,
            _ => panic!("expected Api error"),
        }
    }

    #[test]
    fn explain_rewrites_only_matching_errors() {
        // 设备没给 message（客户端已填上通用说明）→ 换成上下文说明
        let r = explain(api(409, "busy", proto::error_text("busy")), 409, "busy", "镜像还没校验通过");
        assert_eq!(msg(r), "镜像还没校验通过");
        // 设备给了自己的说明 → 附在后面
        let r = explain(api(422, "invalid", "缺少 target"), 422, "invalid", "manifest 没通过");
        assert_eq!(msg(r), "manifest 没通过（设备说明：缺少 target）");
        // 状态码或错误码不同 → 原样
        assert_eq!(msg(explain(api(409, "locked", "锁屏中"), 409, "busy", "x")), "锁屏中");
        assert_eq!(msg(explain(api(404, "busy", "y"), 409, "busy", "x")), "y");
        assert!(explain(Ok(()), 409, "busy", "x").is_ok());
    }

    // ---- M5：对着本机的假设备（一次一个连接，回固定响应）测请求路径和错误说明

    /// 起一个只回一次的假服务端：返回端口和收到的请求行
    async fn fake(status: u16, body: &'static str) -> (u16, tokio::task::JoinHandle<String>) {
        use tokio::io::{AsyncReadExt, AsyncWriteExt};
        let l = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let port = l.local_addr().unwrap().port();
        let h = tokio::spawn(async move {
            let (mut s, _) = l.accept().await.unwrap();
            let mut buf = vec![0u8; 4096];
            let n = s.read(&mut buf).await.unwrap();
            let req = String::from_utf8_lossy(&buf[..n]).to_string();
            let resp = format!(
                "HTTP/1.1 {status} X\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                body.len()
            );
            s.write_all(resp.as_bytes()).await.unwrap();
            req.lines().next().unwrap_or("").to_string()
        });
        (port, h)
    }

    fn client(port: u16) -> DeviceClient {
        DeviceClient::new(http_client(), "127.0.0.1", port, Some("t".into()))
    }

    #[tokio::test]
    async fn m5_requests_use_the_protocol_paths() {
        let (p, h) = fake(200, r#"{"ok":true}"#).await;
        client(p).launch_app("com.fangcun.hello").await.unwrap();
        assert_eq!(h.await.unwrap(), "POST /api/v1/apps/com.fangcun.hello/launch HTTP/1.1");

        let (p, h) = fake(200, r#"{"ok":true,"stopped":true}"#).await;
        assert!(client(p).stop_app().await.unwrap());
        assert_eq!(h.await.unwrap(), "POST /api/v1/apps/stop HTTP/1.1");

        let (p, h) = fake(200, r#"{"ok":true,"stopped":false}"#).await;
        assert!(!client(p).stop_app().await.unwrap());
        h.await.unwrap();

        let (p, h) = fake(200, r#"{"ok":true}"#).await;
        client(p).enable_app("com.fangcun.crash").await.unwrap();
        assert_eq!(h.await.unwrap(), "POST /api/v1/apps/com.fangcun.crash/enable HTTP/1.1");

        let (p, h) = fake(200, r#"{"ok":true}"#).await;
        client(p).delete_app("com.fangcun.hello", true).await.unwrap();
        assert_eq!(h.await.unwrap(), "DELETE /api/v1/apps/com.fangcun.hello?data=1 HTTP/1.1");

        let (p, h) = fake(200, r#"{"ok":true}"#).await;
        client(p).delete_app("com.fangcun.hello", false).await.unwrap();
        assert_eq!(h.await.unwrap(), "DELETE /api/v1/apps/com.fangcun.hello HTTP/1.1");
    }

    #[tokio::test]
    async fn m5_errors_are_explained() {
        // 旧固件：未知路径回 404 not_found
        let (p, h) = fake(404, r#"{"ok":false,"error":"not_found"}"#).await;
        let e = client(p).stop_app().await.unwrap_err();
        assert!(e.to_string().contains("固件太旧"), "{e}");
        h.await.unwrap();

        let (p, h) = fake(422, r#"{"ok":false,"error":"invalid","message":"连续出错 2 次，已停用"}"#).await;
        let e = client(p).launch_app("com.fangcun.crash").await.unwrap_err();
        assert_eq!(e.to_string(), "这个 APP 现在不能启动（设备说明：连续出错 2 次，已停用）");
        h.await.unwrap();

        let (p, h) = fake(409, r#"{"ok":false,"error":"locked"}"#).await;
        let e = client(p).launch_app("com.fangcun.hello").await.unwrap_err();
        assert_eq!(e.code(), Some("locked"));
        h.await.unwrap();

        // POST 遇到 busy 不重试（有副作用）：假服务端只接一次连接，重试会挂住
        let (p, h) = fake(409, r#"{"ok":false,"error":"busy"}"#).await;
        let e = client(p).launch_app("com.fangcun.hello").await.unwrap_err();
        assert_eq!(e.to_string(), "正在运行的 APP 3 秒内没有退出，没能启动");
        h.await.unwrap();
    }
}
