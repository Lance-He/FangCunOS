//! 协议 v1 的纯逻辑部分（不依赖网络和 Tauri，全部可单元测试）。

pub mod discovery;
pub mod frame;
pub mod image;
pub mod leb128;
pub mod names;

use serde::{Deserialize, Serialize};

/// 非 2xx 响应体：`{"ok": false, "error": "<code>", "message": "..."}`
#[derive(Debug, Clone, Deserialize)]
pub struct ErrorBody {
    pub error: String,
    #[serde(default)]
    pub message: String,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct LogLine {
    pub seq: u64,
    pub ms: u64,
    pub level: String,
    pub tag: String,
    pub text: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LogBatch {
    pub next: u64,
    pub dropped: u64,
    pub lines: Vec<LogLine>,
}

/// 错误码 → 给人看的默认中文（设备没给 message 时用）
pub fn error_text(code: &str) -> &'static str {
    match code {
        "bad_request" => "请求格式不对",
        "unauthorized" => "未配对或令牌失效，请重新配对",
        "declined" => "在设备上被取消，或配对码不对",
        "not_found" => "资源不存在",
        "busy" => "设备正忙（正在运行 APP 或有其他操作）",
        "locked" => "设备锁屏中，请先在设备上解锁",
        "expired" => "会话已过期，请重试",
        "too_large" => "内容太大",
        "invalid" => "内容校验失败",
        "rate_limited" => "请求太频繁，请稍后再试",
        "internal" => "设备内部错误",
        "no_card" => "设备没有插卡，或卡没挂载",
        _ => "未知错误",
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_error_body() {
        let e: ErrorBody = serde_json::from_str(r#"{"ok":false,"error":"locked","message":"锁屏中"}"#).unwrap();
        assert_eq!(e.error, "locked");
        assert_eq!(e.message, "锁屏中");
        let e: ErrorBody = serde_json::from_str(r#"{"ok":false,"error":"busy"}"#).unwrap();
        assert_eq!(e.message, "");
        assert_eq!(error_text("busy"), "设备正忙（正在运行 APP 或有其他操作）");
        assert_eq!(error_text("???"), "未知错误");
    }

    #[test]
    fn parses_log_batch() {
        let b: LogBatch = serde_json::from_str(
            r#"{"ok": true, "next": 1234, "dropped": 0,
 "lines": [{"seq": 1200, "ms": 51234, "level": "I", "tag": "pos_net", "text": "connected ok try=1"}]}"#,
        )
        .unwrap();
        assert_eq!(b.next, 1234);
        assert_eq!(b.lines[0].tag, "pos_net");
    }
}
