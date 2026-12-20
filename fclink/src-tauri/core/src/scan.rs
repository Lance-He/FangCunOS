//! UDP 发现：每 2 秒广播 `FCLINK?`，收集设备回复。

use std::collections::HashMap;
use std::net::{IpAddr, Ipv4Addr, SocketAddr};
use std::sync::Arc;
use std::time::{Duration, Instant};

use serde::Serialize;
use tokio::net::UdpSocket;
use tokio::sync::Mutex;

use crate::proto::discovery::{self, Hello};

pub const INTERVAL: Duration = Duration::from_secs(2);
/// 这么久没回复就从列表里去掉（手动添加的除外）
pub const STALE: Duration = Duration::from_secs(7);

#[derive(Debug, Clone)]
pub struct Seen {
    pub hello: Hello,
    pub host: String,
    pub last_seen: Instant,
    pub manual: bool,
}

#[derive(Default)]
pub struct Registry {
    pub seen: HashMap<String, Seen>,
}

impl Registry {
    pub fn upsert(&mut self, hello: Hello, host: String, manual: bool) {
        let manual = manual || self.seen.get(&hello.device_id).map(|s| s.manual).unwrap_or(false);
        self.seen.insert(hello.device_id.clone(), Seen { hello, host, last_seen: Instant::now(), manual });
    }

    pub fn prune(&mut self) {
        self.seen.retain(|_, s| s.manual || s.last_seen.elapsed() < STALE);
    }

    pub fn addr_of(&self, device_id: &str) -> Option<(String, u16)> {
        self.seen.get(device_id).map(|s| (s.host.clone(), s.hello.port))
    }
}

/// 发现报文发往哪些地址：全网广播 + 每个网卡的子网广播（多网卡时 255.255.255.255 只走一张卡）。
fn targets(port: u16) -> Vec<SocketAddr> {
    let mut v = vec![SocketAddr::new(IpAddr::V4(Ipv4Addr::BROADCAST), port)];
    if let Ok(ifs) = if_addrs::get_if_addrs() {
        for i in ifs {
            if let if_addrs::IfAddr::V4(a) = i.addr {
                if a.ip.is_loopback() {
                    continue;
                }
                let b = a.broadcast.unwrap_or_else(|| {
                    let ip = u32::from(a.ip);
                    let mask = u32::from(a.netmask);
                    Ipv4Addr::from(ip | !mask)
                });
                let sa = SocketAddr::new(IpAddr::V4(b), port);
                if !v.contains(&sa) {
                    v.push(sa);
                }
            }
        }
    }
    v
}

/// 一直运行：`enabled()` 为真时每 2 秒扫一次，每轮结束调 `on_round`。
pub async fn run<E, R>(registry: Arc<Mutex<Registry>>, udp_port: u16, enabled: E, on_round: R)
where
    E: Fn() -> bool + Send + 'static,
    R: Fn() + Send + 'static,
{
    let sock = loop {
        match UdpSocket::bind(("0.0.0.0", 0)).await {
            Ok(s) => break Arc::new(s),
            Err(_) => tokio::time::sleep(Duration::from_secs(2)).await,
        }
    };
    let _ = sock.set_broadcast(true);

    // 接收
    let rx = sock.clone();
    let reg = registry.clone();
    tokio::spawn(async move {
        let mut buf = vec![0u8; 2048];
        loop {
            match rx.recv_from(&mut buf).await {
                Ok((n, from)) => {
                    if let Ok(h) = discovery::parse_hello(&buf[..n]) {
                        reg.lock().await.upsert(h, from.ip().to_string(), false);
                    }
                }
                // Windows 上 ICMP 端口不可达会让 recv_from 报 ConnectionReset，忽略即可
                Err(_) => tokio::time::sleep(Duration::from_millis(50)).await,
            }
        }
    });

    loop {
        if enabled() {
            for t in targets(udp_port) {
                let _ = sock.send_to(discovery::PROBE, t).await;
            }
        }
        tokio::time::sleep(INTERVAL).await;
        registry.lock().await.prune();
        on_round();
    }
}

#[derive(Debug, Clone, Serialize)]
pub struct DeviceEntry {
    pub device_id: String,
    pub name: String,
    pub host: String,
    pub port: u16,
    pub os_version: String,
    pub build: String,
    pub model: String,
    pub proto: u32,
    pub too_new: bool,
    /// 这台电脑存了它的令牌
    pub has_token: bool,
    /// 这一轮扫描能看到（或手动添加后能连上）
    pub online: bool,
    pub manual: bool,
}

#[cfg(test)]
mod tests {
    use super::*;

    fn hello(id: &str) -> Hello {
        Hello {
            proto: 1,
            os: "FangCunOS".into(),
            os_version: "0.4.0".into(),
            build: "101b0a30".into(),
            device_id: id.into(),
            name: "Pico-E5F6".into(),
            model: "RDP-G01-W".into(),
            port: 7880,
            paired: false,
        }
    }

    #[test]
    fn registry_upsert_prune() {
        let mut r = Registry::default();
        r.upsert(hello("a1b2c3d4e5f6"), "10.0.0.2".into(), false);
        r.upsert(hello("000000000001"), "10.0.0.3".into(), true);
        assert_eq!(r.addr_of("a1b2c3d4e5f6"), Some(("10.0.0.2".into(), 7880)));
        r.seen.get_mut("a1b2c3d4e5f6").unwrap().last_seen -= STALE + Duration::from_secs(1);
        r.seen.get_mut("000000000001").unwrap().last_seen -= STALE + Duration::from_secs(1);
        r.prune();
        assert!(r.addr_of("a1b2c3d4e5f6").is_none());
        assert!(r.addr_of("000000000001").is_some(), "手动添加的不过期");
        // 已是手动的，再被广播看到也保持手动
        r.upsert(hello("000000000001"), "10.0.0.9".into(), false);
        assert!(r.seen["000000000001"].manual);
    }

    #[test]
    fn broadcast_targets_include_global() {
        let t = targets(7881);
        assert_eq!(t[0], "255.255.255.255:7881".parse().unwrap());
    }
}
