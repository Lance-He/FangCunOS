//! 令牌保存：应用配置目录下的 tokens.json。

use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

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

/// 改名前（PicoLink，0.3.0 及以前）的应用标识，也就是旧配置目录的名字。这里是有意保留的旧名。
pub const LEGACY_CONFIG_DIR: &str = "com.picoos.picolink";

/// 一次性迁移：新位置还没有 tokens.json、而旧配置目录里有时，把旧文件复制过来（旧文件不删）。
/// `new_path` 是 `<配置根>/<新标识>/tokens.json`，旧文件在 `<配置根>/com.picoos.picolink/tokens.json`。
/// 返回是否复制了文件。任何一步失败都当作没有旧文件，不影响启动。
pub fn migrate_legacy_tokens(new_path: &Path) -> bool {
    if new_path.exists() {
        return false;
    }
    let Some(new_dir) = new_path.parent() else { return false };
    let (Some(root), Some(name)) = (new_dir.parent(), new_path.file_name()) else { return false };
    let old = root.join(LEGACY_CONFIG_DIR).join(name);
    if old == new_path || !old.is_file() {
        return false;
    }
    if std::fs::create_dir_all(new_dir).is_err() {
        return false;
    }
    // 先写到临时文件再改名，避免留下半个文件
    let tmp = new_path.with_extension("json.tmp");
    if std::fs::copy(&old, &tmp).is_err() {
        let _ = std::fs::remove_file(&tmp);
        return false;
    }
    if std::fs::rename(&tmp, new_path).is_err() {
        let _ = std::fs::remove_file(&tmp);
        return false;
    }
    true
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
        let dir = std::env::temp_dir().join(format!("fclink_store_{}", std::process::id()));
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

    #[test]
    fn legacy_tokens_are_copied_once() {
        let root = std::env::temp_dir().join(format!("fclink_migrate_{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let old_dir = root.join(LEGACY_CONFIG_DIR);
        let new_path = root.join("com.fangcun.fclink").join("tokens.json");

        // 没有旧文件：什么都不做，也不建目录
        assert!(!migrate_legacy_tokens(&new_path));
        assert!(!new_path.exists());
        assert!(!new_path.parent().unwrap().exists());

        // 旧目录里有令牌：复制过来，旧文件原样保留
        let old_path = old_dir.join("tokens.json");
        let mut old = TokenStore::load(Some(old_path.clone()));
        old.put("a1b2c3d4e5f6", dev(&"a".repeat(32))).unwrap();
        let old_bytes = std::fs::read(&old_path).unwrap();
        assert!(migrate_legacy_tokens(&new_path));
        assert_eq!(std::fs::read(&new_path).unwrap(), old_bytes);
        assert_eq!(std::fs::read(&old_path).unwrap(), old_bytes);
        assert!(!new_path.with_extension("json.tmp").exists());
        let s = TokenStore::load(Some(new_path.clone()));
        assert_eq!(s.get("a1b2c3d4e5f6").unwrap().token, "a".repeat(32));

        // 新文件已经在：不再覆盖（之后在新位置的改动不会被旧文件冲掉）
        let mut s = TokenStore::load(Some(new_path.clone()));
        s.remove("a1b2c3d4e5f6").unwrap();
        assert!(!migrate_legacy_tokens(&new_path));
        assert!(TokenStore::load(Some(new_path.clone())).all().is_empty());
        assert_eq!(std::fs::read(&old_path).unwrap(), old_bytes);

        let _ = std::fs::remove_dir_all(&root);
    }
}
