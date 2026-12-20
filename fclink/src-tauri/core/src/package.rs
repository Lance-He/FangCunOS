//! 本机的 APP 包（文件夹或 .zip）和固件文件的读取与检查。

use std::io::Read;
use std::path::{Path, PathBuf};

use serde::Serialize;
use serde_json::Value;
use sha2::{Digest, Sha256};

use crate::client::LinkError;
use crate::proto::image::{self, ImageInfo};
use crate::proto::names;

/// 协议：单个文件上限 4 MB
pub const FILE_MAX: u64 = 4 * 1024 * 1024;
/// 电脑端自己的防呆上限：整个包
pub const PACKAGE_MAX: u64 = 32 * 1024 * 1024;
pub const MAX_FILES: usize = 256;

#[derive(Debug, Clone)]
pub struct AppPackage {
    /// 设备上的目录名 = manifest 的 id
    pub dir: String,
    pub name: String,
    pub version: String,
    /// (相对路径，用 `/` 分隔, 内容)
    pub files: Vec<(String, Vec<u8>)>,
}

impl AppPackage {
    pub fn total_bytes(&self) -> u64 {
        self.files.iter().map(|(_, d)| d.len() as u64).sum()
    }
}

#[derive(Debug, Clone, Serialize)]
pub struct AppPackageSummary {
    pub dir: String,
    pub name: String,
    pub version: String,
    pub files: usize,
    pub bytes: u64,
}

impl From<&AppPackage> for AppPackageSummary {
    fn from(p: &AppPackage) -> Self {
        AppPackageSummary {
            dir: p.dir.clone(),
            name: p.name.clone(),
            version: p.version.clone(),
            files: p.files.len(),
            bytes: p.total_bytes(),
        }
    }
}

fn err(m: impl Into<String>) -> LinkError {
    LinkError::local(m)
}

/// 读 APP 文件夹或 .zip，按协议的名字规则检查。
pub fn load_app(path: &Path) -> Result<AppPackage, LinkError> {
    let files = if path.is_dir() {
        read_dir_files(path)?
    } else if path.extension().map(|e| e.eq_ignore_ascii_case("zip")).unwrap_or(false) {
        read_zip_files(path)?
    } else {
        return Err(err("请选择 APP 文件夹或 .zip 文件"));
    };
    build_package(files)
}

/// 文件列表 → 包。zip 里如果只有一个顶层目录，自动去掉这一层。
pub fn build_package(mut files: Vec<(String, Vec<u8>)>) -> Result<AppPackage, LinkError> {
    files.retain(|(p, _)| !p.ends_with('/'));
    if !files.iter().any(|(p, _)| p == "manifest.json") {
        let tops: std::collections::BTreeSet<&str> = files.iter().filter_map(|(p, _)| p.split_once('/').map(|x| x.0)).collect();
        let all_nested = files.iter().all(|(p, _)| p.contains('/'));
        if tops.len() == 1 && all_nested {
            let top = format!("{}/", tops.into_iter().next().unwrap());
            files = files.into_iter().map(|(p, d)| (p[top.len()..].to_string(), d)).collect();
        }
    }
    let manifest = files
        .iter()
        .find(|(p, _)| p == "manifest.json")
        .ok_or_else(|| err("包里没有 manifest.json"))?;
    let m: Value = serde_json::from_slice(&manifest.1).map_err(|e| err(format!("manifest.json 不是合法 JSON：{e}")))?;
    let id = m.get("id").and_then(Value::as_str).ok_or_else(|| err("manifest.json 缺少 id"))?.to_string();
    if !names::dir_valid(&id) {
        return Err(err(format!(
            "manifest 的 id “{id}” 不合规则：只能用小写字母、数字和 . _ -，3–64 个字符，不能以 . 开头，不能含 ..（例如 com.fangcun.sketch）"
        )));
    }
    let name = match m.get("name") {
        Some(Value::String(s)) => s.clone(),
        Some(Value::Object(o)) => o
            .get("zh")
            .or_else(|| o.get("en"))
            .and_then(Value::as_str)
            .unwrap_or(&id)
            .to_string(),
        _ => id.clone(),
    };
    let version = m.get("version").and_then(Value::as_str).unwrap_or("").to_string();
    if files.len() > MAX_FILES {
        return Err(err(format!("文件太多（{} 个，上限 {MAX_FILES}）", files.len())));
    }
    let mut total = 0u64;
    for (p, d) in &files {
        if !names::path_valid(p) {
            return Err(err(format!(
                "文件路径 “{p}” 不合协议：每段只能用字母、数字、. _ -，每段 1–48 个字符，最多 4 层"
            )));
        }
        if d.len() as u64 > FILE_MAX {
            return Err(err(format!("文件 “{p}” 超过 4 MB")));
        }
        total += d.len() as u64;
    }
    if total > PACKAGE_MAX {
        return Err(err("整个包超过 32 MB"));
    }
    // manifest 最后传：设备上提交前它都不会被扫描，但这样中途失败时更容易看出包不完整
    files.sort_by(|a, b| (a.0 == "manifest.json").cmp(&(b.0 == "manifest.json")).then(a.0.cmp(&b.0)));
    Ok(AppPackage { dir: id, name, version, files })
}

fn read_dir_files(root: &Path) -> Result<Vec<(String, Vec<u8>)>, LinkError> {
    let mut out = Vec::new();
    let mut stack: Vec<PathBuf> = vec![root.to_path_buf()];
    while let Some(d) = stack.pop() {
        let rd = std::fs::read_dir(&d).map_err(|e| err(format!("读不了文件夹 {}：{e}", d.display())))?;
        for ent in rd {
            let ent = ent.map_err(|e| err(e.to_string()))?;
            let p = ent.path();
            let fname = ent.file_name().to_string_lossy().into_owned();
            if fname.starts_with('.') {
                continue; // 隐藏文件（.DS_Store 等）
            }
            if p.is_dir() {
                stack.push(p);
                continue;
            }
            let meta = ent.metadata().map_err(|e| err(e.to_string()))?;
            if meta.len() > FILE_MAX {
                return Err(err(format!("文件 “{}” 超过 4 MB", p.display())));
            }
            let rel = p.strip_prefix(root).map_err(|e| err(e.to_string()))?;
            let rel: Vec<String> = rel.components().map(|c| c.as_os_str().to_string_lossy().into_owned()).collect();
            let data = std::fs::read(&p).map_err(|e| err(format!("读不了 {}：{e}", p.display())))?;
            out.push((rel.join("/"), data));
            if out.len() > MAX_FILES {
                return Err(err(format!("文件太多（上限 {MAX_FILES}）")));
            }
        }
    }
    Ok(out)
}

fn read_zip_files(path: &Path) -> Result<Vec<(String, Vec<u8>)>, LinkError> {
    let f = std::fs::File::open(path).map_err(|e| err(format!("打不开 {}：{e}", path.display())))?;
    let mut z = zip::ZipArchive::new(f).map_err(|e| err(format!("不是有效的 zip：{e}")))?;
    let mut out = Vec::new();
    for i in 0..z.len() {
        let mut ent = z.by_index(i).map_err(|e| err(format!("zip 读取失败：{e}")))?;
        if ent.is_dir() {
            continue;
        }
        let name = ent.name().replace('\\', "/");
        if name.split('/').any(|s| s.starts_with('.') && s != "." && s != "..") || name.starts_with("__MACOSX/") {
            continue;
        }
        if ent.size() > FILE_MAX {
            return Err(err(format!("文件 “{name}” 超过 4 MB")));
        }
        let mut data = Vec::with_capacity(ent.size() as usize);
        ent.by_ref().take(FILE_MAX + 1).read_to_end(&mut data).map_err(|e| err(format!("解压 {name} 失败：{e}")))?;
        out.push((name, data));
        if out.len() > MAX_FILES {
            return Err(err(format!("文件太多（上限 {MAX_FILES}）")));
        }
    }
    Ok(out)
}

// ---------------------------------------------------------------- 固件

#[derive(Debug, Clone, Serialize)]
pub struct FirmwareSummary {
    pub path: String,
    pub file_name: String,
    pub size: u64,
    pub sha256: String,
    pub info: ImageInfo,
    /// 升级后设备 /hello 里应当出现的 build
    pub build_id: String,
}

pub fn load_firmware(path: &Path) -> Result<(FirmwareSummary, Vec<u8>), LinkError> {
    let meta = std::fs::metadata(path).map_err(|e| err(format!("打不开 {}：{e}", path.display())))?;
    if meta.len() > image::OTA_MAX {
        return Err(err(format!("镜像 {} 字节，超过 3 MB 上限", meta.len())));
    }
    let data = std::fs::read(path).map_err(|e| err(format!("读不了 {}：{e}", path.display())))?;
    let info = image::verify_image(&data).map_err(|e| err(e.to_string()))?;
    if info.project_name != image::EXPECTED_PROJECT {
        return Err(err(format!("这不是 FangCunOS 固件（project_name = “{}”）", info.project_name)));
    }
    let sha256 = hex::encode(Sha256::digest(&data));
    let s = FirmwareSummary {
        path: path.display().to_string(),
        file_name: path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default(),
        size: data.len() as u64,
        sha256,
        build_id: info.build_id(),
        info,
    };
    Ok((s, data))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn manifest(id: &str) -> Vec<u8> {
        format!(r#"{{"manifest":1,"id":"{id}","name":{{"zh":"画板","en":"Sketch"}},"version":"1.2.0"}}"#).into_bytes()
    }

    #[test]
    fn flat_package() {
        let p = build_package(vec![
            ("app.elf".into(), vec![1; 10]),
            ("manifest.json".into(), manifest("sketch")),
            ("res/a.g4".into(), vec![2; 5]),
        ])
        .unwrap();
        assert_eq!(p.dir, "sketch");
        assert_eq!(p.name, "画板");
        assert_eq!(p.version, "1.2.0");
        assert_eq!(p.files.last().unwrap().0, "manifest.json");
        assert_eq!(p.total_bytes() as usize, 15 + manifest("sketch").len());
    }

    #[test]
    fn strips_single_top_folder() {
        let p = build_package(vec![
            ("sketch/".into(), vec![]),
            ("sketch/manifest.json".into(), manifest("sketch")),
            ("sketch/app.elf".into(), vec![1]),
        ])
        .unwrap();
        assert!(p.files.iter().any(|(n, _)| n == "app.elf"));
    }

    #[test]
    fn rejects_problems() {
        assert!(build_package(vec![("app.elf".into(), vec![1])]).is_err());
        assert!(build_package(vec![("manifest.json".into(), b"{".to_vec())]).is_err());
        assert!(build_package(vec![("manifest.json".into(), b"{}".to_vec())]).is_err());
        // id 带点是正常的；大写、以点开头、含 .. 都不行
        assert_eq!(build_package(vec![("manifest.json".into(), manifest("com.example.sketch"))]).unwrap().dir, "com.example.sketch");
        for bad in ["Com.example", ".hidden", "com..x", "ab"] {
            let e = build_package(vec![("manifest.json".into(), manifest(bad))]).unwrap_err();
            assert!(e.to_string().contains(bad), "{bad}");
        }
        // 路径不合规
        assert!(build_package(vec![("manifest.json".into(), manifest("ok_app")), ("a b.txt".into(), vec![])]).is_err());
        assert!(build_package(vec![("manifest.json".into(), manifest("ok_app")), ("a/b/c/d/e".into(), vec![])]).is_err());
        // 单个文件超过 4 MB
        let big = vec![0u8; FILE_MAX as usize + 1];
        assert!(build_package(vec![("manifest.json".into(), manifest("ok_app")), ("x.bin".into(), big)]).is_err());
    }

    #[test]
    fn folder_and_zip_on_disk() {
        let root = std::env::temp_dir().join(format!("fclink_pkg_test_{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let app = root.join("hello");
        std::fs::create_dir_all(app.join("res")).unwrap();
        std::fs::write(app.join("manifest.json"), manifest("hello")).unwrap();
        std::fs::write(app.join("app.elf"), [7u8; 100]).unwrap();
        std::fs::write(app.join("res").join("x.g4"), [1u8; 3]).unwrap();
        std::fs::write(app.join(".DS_Store"), [0u8; 3]).unwrap();
        let p = load_app(&app).unwrap();
        assert_eq!(p.dir, "hello");
        let mut names: Vec<_> = p.files.iter().map(|f| f.0.clone()).collect();
        names.sort();
        assert_eq!(names, ["app.elf", "manifest.json", "res/x.g4"]);

        // zip（带顶层目录）
        let zp = root.join("hello.zip");
        {
            let f = std::fs::File::create(&zp).unwrap();
            let mut w = zip::ZipWriter::new(f);
            let o = zip::write::SimpleFileOptions::default();
            use std::io::Write;
            w.start_file("hello/manifest.json", o).unwrap();
            w.write_all(&manifest("hello")).unwrap();
            w.start_file("hello/app.elf", o).unwrap();
            w.write_all(&[9u8; 50]).unwrap();
            w.start_file("__MACOSX/hello/._app.elf", o).unwrap();
            w.write_all(&[0u8; 5]).unwrap();
            w.finish().unwrap();
        }
        let p = load_app(&zp).unwrap();
        assert_eq!(p.files.len(), 2);
        assert!(load_app(&root.join("nothing.txt")).is_err());
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn firmware_file() {
        let root = std::env::temp_dir().join(format!("fclink_fw_test_{}", std::process::id()));
        std::fs::create_dir_all(&root).unwrap();
        let good = root.join("fangcunos.bin");
        std::fs::write(&good, image::build_test_image("0.5.0", "fangcunos", 2000)).unwrap();
        let (s, data) = load_firmware(&good).unwrap();
        assert_eq!(s.info.version, "0.5.0");
        assert_eq!(s.size as usize, data.len());
        assert_eq!(s.sha256, hex::encode(Sha256::digest(&data)));
        assert_eq!(s.build_id, "a0a1a2a3");
        let other = root.join("other.bin");
        std::fs::write(&other, image::build_test_image("1", "other", 10)).unwrap();
        assert!(load_firmware(&other).unwrap_err().to_string().contains("不是 FangCunOS"));
        let bad = root.join("bad.bin");
        std::fs::write(&bad, [0u8; 10]).unwrap();
        assert!(load_firmware(&bad).is_err());
        let _ = std::fs::remove_dir_all(&root);
    }
}
