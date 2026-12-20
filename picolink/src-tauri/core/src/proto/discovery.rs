//! 发现报文（协议第 2 节）和 /hello 的内容。

use serde::{Deserialize, Serialize};

pub const PROBE: &[u8; 9] = b"PICOLINK?";
pub const UDP_PORT: u16 = 7881;
pub const HTTP_PORT: u16 = 7880;
/// 本软件支持的协议版本
pub const PROTO: u32 = 1;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Hello {
    pub proto: u32,
    pub os: String,
    pub os_version: String,
    pub build: String,
    pub device_id: String,
    pub name: String,
    pub model: String,
    pub port: u16,
    pub paired: bool,
}

#[derive(Debug, Clone, PartialEq, Eq, thiserror::Error)]
pub enum HelloError {
    #[error("不是 JSON 或缺字段：{0}")]
    Json(String),
    #[error("device_id 不是 12 位十六进制：{0}")]
    BadDeviceId(String),
    #[error("端口为 0")]
    BadPort,
}

impl Hello {
    /// 设备的协议比我们新：提示“请更新 PicoLink”，不连接
    pub fn too_new(&self) -> bool {
        self.proto > PROTO
    }
}

/// 解析 UDP 回复或 /hello 响应体（后者带 `ok`，忽略）。
pub fn parse_hello(data: &[u8]) -> Result<Hello, HelloError> {
    let h: Hello = serde_json::from_slice(data).map_err(|e| HelloError::Json(e.to_string()))?;
    let id_ok = h.device_id.len() == 12 && h.device_id.bytes().all(|c| c.is_ascii_digit() || (b'a'..=b'f').contains(&c));
    if !id_ok {
        return Err(HelloError::BadDeviceId(h.device_id));
    }
    if h.port == 0 {
        return Err(HelloError::BadPort);
    }
    Ok(h)
}

/// 用户手动输入的地址：`ip`、`ip:port`、`host:port`。返回 (host, port)。
pub fn parse_manual_addr(s: &str) -> Option<(String, u16)> {
    let s = s.trim();
    let s = s.strip_prefix("http://").unwrap_or(s).trim_end_matches('/');
    if s.is_empty() || s.contains(char::is_whitespace) || s.contains('/') {
        return None;
    }
    if let Some((host, port)) = s.rsplit_once(':') {
        if host.contains(':') {
            return None; // IPv6 不支持（设备只有 IPv4）
        }
        let port: u16 = port.parse().ok().filter(|&p| p != 0)?;
        if host.is_empty() {
            return None;
        }
        return Some((host.to_string(), port));
    }
    Some((s.to_string(), HTTP_PORT))
}

#[cfg(test)]
mod tests {
    use super::*;

    const SAMPLE: &str = r#"{"proto": 1, "os": "PicoOS", "os_version": "0.4.0", "build": "101b0a30",
 "device_id": "a1b2c3d4e5f6", "name": "Pico-E5F6", "model": "RDP-G01-W",
 "port": 7880, "paired": false}"#;

    #[test]
    fn parses_udp_reply() {
        let h = parse_hello(SAMPLE.as_bytes()).unwrap();
        assert_eq!(h.device_id, "a1b2c3d4e5f6");
        assert_eq!(h.name, "Pico-E5F6");
        assert_eq!(h.port, 7880);
        assert!(!h.paired);
        assert!(!h.too_new());
    }

    #[test]
    fn parses_http_hello_with_ok_and_unknown_fields() {
        let s = SAMPLE.replace("{\"proto\"", "{\"ok\": true, \"future\": [1], \"proto\"");
        let h = parse_hello(s.as_bytes()).unwrap();
        assert_eq!(h.os_version, "0.4.0");
    }

    #[test]
    fn newer_proto_is_flagged() {
        let s = SAMPLE.replace("\"proto\": 1", "\"proto\": 2");
        assert!(parse_hello(s.as_bytes()).unwrap().too_new());
    }

    #[test]
    fn rejects_garbage_and_missing_fields() {
        assert!(matches!(parse_hello(b"PICOLINK?"), Err(HelloError::Json(_))));
        assert!(matches!(parse_hello(b""), Err(HelloError::Json(_))));
        assert!(matches!(parse_hello(br#"{"proto":1}"#), Err(HelloError::Json(_))));
        let s = SAMPLE.replace("\"port\": 7880,", "");
        assert!(matches!(parse_hello(s.as_bytes()), Err(HelloError::Json(_))));
        let s = SAMPLE.replace("\"paired\": false", "\"paired\": \"no\"");
        assert!(matches!(parse_hello(s.as_bytes()), Err(HelloError::Json(_))));
    }

    #[test]
    fn rejects_bad_device_id_and_port() {
        let s = SAMPLE.replace("a1b2c3d4e5f6", "A1B2C3D4E5F6");
        assert!(matches!(parse_hello(s.as_bytes()), Err(HelloError::BadDeviceId(_))));
        let s = SAMPLE.replace("a1b2c3d4e5f6", "a1b2c3");
        assert!(matches!(parse_hello(s.as_bytes()), Err(HelloError::BadDeviceId(_))));
        let s = SAMPLE.replace("7880", "0");
        assert_eq!(parse_hello(s.as_bytes()), Err(HelloError::BadPort));
        let s = SAMPLE.replace("7880", "70000");
        assert!(matches!(parse_hello(s.as_bytes()), Err(HelloError::Json(_))));
    }

    #[test]
    fn manual_addresses() {
        assert_eq!(parse_manual_addr("192.168.1.23"), Some(("192.168.1.23".into(), 7880)));
        assert_eq!(parse_manual_addr(" 192.168.1.23:8080 "), Some(("192.168.1.23".into(), 8080)));
        assert_eq!(parse_manual_addr("http://10.0.0.2:7880/"), Some(("10.0.0.2".into(), 7880)));
        assert_eq!(parse_manual_addr("pico.local"), Some(("pico.local".into(), 7880)));
        assert_eq!(parse_manual_addr(""), None);
        assert_eq!(parse_manual_addr("1.2.3.4:0"), None);
        assert_eq!(parse_manual_addr("1.2.3.4:abc"), None);
        assert_eq!(parse_manual_addr(":7880"), None);
        assert_eq!(parse_manual_addr("a b"), None);
        assert_eq!(parse_manual_addr("::1"), None);
    }
}
