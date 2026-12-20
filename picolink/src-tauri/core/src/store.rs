//! 令牌保存：应用配置目录下的 tokens.json。

use std::collections::BTreeMap;
use std::path::PathBuf;

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct PairedDevice {
    pub token: String,
    pub name: String,
    pub host: String,
    pub port: u16,
    #[serde(default)]
    pub os_version: String,
    /// 配对时间（Unix 秒）
    pub paired_at: u64,
}

#[derive(Debug, Default, Serialize, Deserialize)]
struct FileFormat {
    version: u32,
    devices: BTreeMap<String, PairedDevice>,
}

pub struct TokenStore {
    path: Option<PathBuf>,
    devices: BTreeMap<String, PairedDevice>,
}

impl TokenStore {
    /// 读不到或格式坏时从空开始（坏文件改名留底，不覆盖）。
    pub fn load(path: Option<PathBuf>) -> Self {
        let mut devices = BTreeMap::new();
        if let Some(p) = &path {
            if let Ok(text) = std::fs::read_to_string(p) {
                match serde_json::from_str::<FileFormat>(&text) {
                    Ok(f) => devices = f.devices,
                    Err(_) => {
                        let _ = std::fs::rename(p, p.with_extension("json.bad"));
                    }
                }
            }
        }
        TokenStore { path, devices }
    }

    pub fn get(&self, device_id: &str) -> Option<&PairedDevice> {
        self.devices.get(device_id)
    }

    pub fn all(&self) -> &BTreeMap<String, PairedDevice> {
        &self.devices
    }

    pub fn put(&mut self, device_id: &str, d: PairedDevice) -> std::io::Result<()> {
        self.devices.insert(device_id.to_string(), d);
        self.save()
    }

    pub fn update_addr(&mut self, device_id: &str, host: &str, port: u16, os_version: &str) -> std::io::Result<()> {
        let changed = match self.devices.get_mut(device_id) {
            Some(d) if d.host != host || d.port != port || d.os_version != os_version => {
                d.host = host.to_string();
                d.port = port;
                d.os_version = os_version.to_string();
                true
            }
            _ => false,
        };
        if changed {
            self.save()
        } else {
            Ok(())
        }
    }

    pub fn remove(&mut self, device_id: &str) -> std::io::Result<()> {
        if self.devices.remove(device_id).is_some() {
            self.save()?;
        }
        Ok(())
    }

    fn save(&self) -> std::io::Result<()> {
        let Some(p) = &self.path else { return Ok(()) };
        if let Some(dir) = p.parent() {
            std::fs::create_dir_all(dir)?;
        }
        let f = FileFormat { version: 1, devices: self.devices.clone() };
        let tmp = p.with_extension("json.tmp");
        std::fs::write(&tmp, serde_json::to_vec_pretty(&f).map_err(std::io::Error::other)?)?;
        std::fs::rename(&tmp, p)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn dev(t: &str) -> PairedDevice {
        PairedDevice { token: t.into(), name: "Pico-E5F6".into(), host: "1.2.3.4".into(), port: 7880, os_version: "0.4.0".into(), paired_at: 1 }
    }

    #[test]
    fn save_and_reload() {
        let dir = std::env::temp_dir().join(format!("picolink_store_{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        let p = dir.join("sub").join("tokens.json");
        let mut s = TokenStore::load(Some(p.clone()));
        assert!(s.get("a1b2c3d4e5f6").is_none());
        s.put("a1b2c3d4e5f6", dev(&"a".repeat(32))).unwrap();
        s.update_addr("a1b2c3d4e5f6", "5.6.7.8", 7880, "0.5.0").unwrap();
        let s2 = TokenStore::load(Some(p.clone()));
        let d = s2.get("a1b2c3d4e5f6").unwrap();
        assert_eq!(d.host, "5.6.7.8");
        assert_eq!(d.os_version, "0.5.0");
        let mut s3 = TokenStore::load(Some(p.clone()));
        s3.remove("a1b2c3d4e5f6").unwrap();
        assert!(TokenStore::load(Some(p.clone())).all().is_empty());
        // 坏文件
        std::fs::write(&p, "{oops").unwrap();
        assert!(TokenStore::load(Some(p.clone())).all().is_empty());
        assert!(p.with_extension("json.bad").exists());
        let _ = std::fs::remove_dir_all(&dir);
    }
}
