//! ESP-IDF 应用镜像头（只读出 FCLink 需要的字段）。
//!
//! 布局（esp_image_format.h / esp_app_format.h）：
//! - 0：`esp_image_header_t`，24 字节，byte0 = 0xE9，byte23 = hash_appended
//! - 24：第一个 `esp_image_segment_header_t`，8 字节
//! - 32：`esp_app_desc_t`：magic(u32 0xABCD5432)、secure_version(u32)、reserv1[2](u32)、
//!   version[32]、project_name[32]、time[16]、date[16]、idf_ver[32]、app_elf_sha256[32] …

use serde::Serialize;
use sha2::{Digest, Sha256};

pub const IMAGE_MAGIC: u8 = 0xE9;
pub const APP_DESC_MAGIC: u32 = 0xABCD_5432;
pub const DESC_OFFSET: usize = 24 + 8;
pub const MIN_LEN: usize = DESC_OFFSET + 176;
/// 协议 3.8：镜像上限 3 MB
pub const OTA_MAX: u64 = 3 * 1024 * 1024;
pub const EXPECTED_PROJECT: &str = "fangcunos";

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct ImageInfo {
    pub version: String,
    pub project_name: String,
    pub time: String,
    pub date: String,
    pub idf_ver: String,
    /// `app_elf_sha256` 的十六进制。设备 /hello 的 `build` 是它的前 8 位。
    pub elf_sha256: String,
    pub hash_appended: bool,
}

impl ImageInfo {
    /// 升级后设备 /hello 里应当出现的 `build`
    pub fn build_id(&self) -> String {
        self.elf_sha256.chars().take(8).collect()
    }
}

#[derive(Debug, Clone, PartialEq, Eq, thiserror::Error)]
pub enum ImageError {
    #[error("文件太短（{0} 字节），不是 ESP 应用镜像")]
    TooShort(usize),
    #[error("镜像头 magic 是 0x{0:02X}，不是 0xE9")]
    BadImageMagic(u8),
    #[error("找不到 esp_app_desc_t（magic 0x{0:08X}）")]
    BadDescMagic(u32),
    #[error("镜像末尾的 SHA-256 与内容不符，文件可能损坏")]
    BadAppendedHash,
}

fn cstr(b: &[u8]) -> String {
    let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
    String::from_utf8_lossy(&b[..end]).into_owned()
}

pub fn parse_image(data: &[u8]) -> Result<ImageInfo, ImageError> {
    if data.len() < MIN_LEN {
        return Err(ImageError::TooShort(data.len()));
    }
    if data[0] != IMAGE_MAGIC {
        return Err(ImageError::BadImageMagic(data[0]));
    }
    let d = DESC_OFFSET;
    let magic = u32::from_le_bytes([data[d], data[d + 1], data[d + 2], data[d + 3]]);
    if magic != APP_DESC_MAGIC {
        return Err(ImageError::BadDescMagic(magic));
    }
    Ok(ImageInfo {
        version: cstr(&data[d + 16..d + 48]),
        project_name: cstr(&data[d + 48..d + 80]),
        time: cstr(&data[d + 80..d + 96]),
        date: cstr(&data[d + 96..d + 112]),
        idf_ver: cstr(&data[d + 112..d + 144]),
        elf_sha256: hex::encode(&data[d + 144..d + 176]),
        hash_appended: data[23] == 1,
    })
}

/// 解析 + 校验末尾附加的 SHA-256（若有）。
pub fn verify_image(data: &[u8]) -> Result<ImageInfo, ImageError> {
    let info = parse_image(data)?;
    if info.hash_appended {
        if data.len() < MIN_LEN + 32 {
            return Err(ImageError::BadAppendedHash);
        }
        let (body, tail) = data.split_at(data.len() - 32);
        if Sha256::digest(body).as_slice() != tail {
            return Err(ImageError::BadAppendedHash);
        }
    }
    Ok(info)
}

/// OTA 是否成功（协议 2026-12-20）：build（ELF SHA-256 前 8 位）变了，并且设备报的 os_version
/// 等于镜像头里的 version。镜像没写 version 时只看 build。
pub fn ota_succeeded(before_build: &str, after_build: &str, after_version: &str, image_version: &str) -> bool {
    after_build != before_build && (image_version.is_empty() || after_version == image_version)
}

#[cfg(test)]
pub(crate) fn build_test_image(version: &str, project: &str, body: usize) -> Vec<u8> {
    let mut v = vec![0u8; 24];
    v[0] = IMAGE_MAGIC;
    v[1] = 1;
    v[23] = 1;
    v.extend_from_slice(&0x3C00_0020u32.to_le_bytes());
    v.extend_from_slice(&(256 + body as u32).to_le_bytes());
    let mut desc = vec![0u8; 256];
    desc[0..4].copy_from_slice(&APP_DESC_MAGIC.to_le_bytes());
    desc[16..16 + version.len()].copy_from_slice(version.as_bytes());
    desc[48..48 + project.len()].copy_from_slice(project.as_bytes());
    desc[80..88].copy_from_slice(b"12:00:00");
    desc[96..107].copy_from_slice(b"Dec 19 2026");
    desc[112..116].copy_from_slice(b"v6.1");
    for (i, b) in desc[144..176].iter_mut().enumerate() {
        *b = 0xA0 + i as u8;
    }
    v.extend_from_slice(&desc);
    v.extend((0..body).map(|i| (i * 7) as u8));
    let h = Sha256::digest(&v);
    v.extend_from_slice(&h);
    v
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_fields() {
        let img = build_test_image("0.5.0", "fangcunos", 1000);
        let info = verify_image(&img).unwrap();
        assert_eq!(info.version, "0.5.0");
        assert_eq!(info.project_name, "fangcunos");
        assert_eq!(info.idf_ver, "v6.1");
        assert_eq!(info.date, "Dec 19 2026");
        assert!(info.hash_appended);
        assert_eq!(info.build_id(), "a0a1a2a3");
        assert_eq!(info.elf_sha256.len(), 64);
    }

    #[test]
    fn full_length_strings_without_nul() {
        let v = "v".repeat(32);
        let mut img = build_test_image("x", "fangcunos", 0);
        img[DESC_OFFSET + 16..DESC_OFFSET + 48].copy_from_slice(v.as_bytes());
        assert_eq!(parse_image(&img).unwrap().version, v);
    }

    #[test]
    fn other_project_is_parsed_not_rejected() {
        // 是否 fangcunos 由调用方判断（界面要能显示“这不是 FangCunOS 固件”）
        let img = build_test_image("1.0", "hello_world", 10);
        assert_eq!(parse_image(&img).unwrap().project_name, "hello_world");
    }

    #[test]
    fn rejects_short() {
        assert_eq!(parse_image(&[0xE9; 100]), Err(ImageError::TooShort(100)));
        assert_eq!(parse_image(&[]), Err(ImageError::TooShort(0)));
    }

    #[test]
    fn rejects_bad_magics() {
        let mut img = build_test_image("1", "fangcunos", 0);
        img[0] = 0x7F;
        assert_eq!(parse_image(&img), Err(ImageError::BadImageMagic(0x7F)));
        let mut img = build_test_image("1", "fangcunos", 0);
        img[DESC_OFFSET] = 0;
        assert!(matches!(parse_image(&img), Err(ImageError::BadDescMagic(_))));
    }

    #[test]
    fn detects_corruption_via_appended_hash() {
        let mut img = build_test_image("1", "fangcunos", 500);
        img[400] ^= 1;
        assert!(parse_image(&img).is_ok());
        assert_eq!(verify_image(&img), Err(ImageError::BadAppendedHash));
    }

    #[test]
    fn no_hash_appended_skips_check() {
        let mut img = build_test_image("1", "fangcunos", 500);
        img[23] = 0;
        img[400] ^= 1;
        assert!(!verify_image(&img).unwrap().hash_appended);
    }

    /// 真实的 fangcunos.bin 存在时顺便解析一下（只读）
    #[test]
    fn real_firmware_if_present() {
        let p = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../fangcunos/build/fangcunos.bin");
        if let Ok(data) = std::fs::read(p) {
            let info = verify_image(&data).unwrap();
            assert_eq!(info.project_name, "fangcunos");
            assert!(info.hash_appended);
        }
    }

    #[test]
    fn ota_success_rule() {
        assert!(ota_succeeded("aaaaaaaa", "bbbbbbbb", "0.5.0", "0.5.0"));
        // build 没变：重启后还是旧固件（或退回了）
        assert!(!ota_succeeded("aaaaaaaa", "aaaaaaaa", "0.5.0", "0.5.0"));
        // build 变了但版本对不上
        assert!(!ota_succeeded("aaaaaaaa", "bbbbbbbb", "0.4.0", "0.5.0"));
        // 镜像没写版本：只看 build
        assert!(ota_succeeded("aaaaaaaa", "bbbbbbbb", "0.4.0", ""));
    }
}
