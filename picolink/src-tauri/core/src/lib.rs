//! PicoLink 协议 v1 的电脑端核心（不依赖 Tauri，单元测试不需要图形环境）。

pub mod client;
pub mod package;
pub mod proto;
pub mod scan;
pub mod store;
