//! 协议 3.6 的名字规则（电脑端先检查一遍，给出清楚的提示）。

/// `<dir>` 就是 APP 的 id（2026-12-20）：`[a-z0-9._-]{3,64}`，不能以 `.` 开头，不能含 `..`。
pub fn dir_valid(d: &str) -> bool {
    (3..=64).contains(&d.len())
        && d.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || c == b'.' || c == b'_' || c == b'-')
        && !d.starts_with('.')
        && !d.contains("..")
}

/// `<path>`：按 `/` 分段，每段 `[A-Za-z0-9._-]{1,48}`，不能是 `.` 或 `..`，最多 4 段。
pub fn path_valid(p: &str) -> bool {
    let segs: Vec<&str> = p.split('/').collect();
    !segs.is_empty()
        && segs.len() <= 4
        && segs.iter().all(|s| {
            (1..=48).contains(&s.len())
                && *s != "."
                && *s != ".."
                && s.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'.' || c == b'_' || c == b'-')
        })
}

/// 配对时报给设备的电脑名（协议 §4）：只保留可打印 ASCII，其他字符变成 `?`；
/// 去掉首尾空白，最多 32 个；空的用 "PicoLink"。
pub fn pair_host_name(raw: &str) -> String {
    let s: String = raw
        .trim()
        .chars()
        .map(|c| if (' '..='~').contains(&c) { c } else { '?' })
        .take(32)
        .collect();
    let s = s.trim().to_string();
    if s.is_empty() {
        "PicoLink".into()
    } else {
        s
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dirs() {
        assert!(dir_valid("sketch"));
        assert!(dir_valid("com.picoos.sketch"));
        assert!(dir_valid("com.picoos.plk-e2e"));
        assert!(dir_valid("a_b-9"));
        assert!(dir_valid("abc"));
        assert!(dir_valid("sketch."));
        assert!(dir_valid(&"a".repeat(64)));
        assert!(!dir_valid(&"a".repeat(65)));
        assert!(!dir_valid("ab"));
        assert!(!dir_valid(""));
        assert!(!dir_valid(".sketch"));
        assert!(!dir_valid("com..sketch"));
        assert!(!dir_valid("Sketch"));
        assert!(!dir_valid("a b"));
        assert!(!dir_valid("a/b"));
        assert!(!dir_valid("画板"));
    }

    #[test]
    fn paths() {
        assert!(path_valid("manifest.json"));
        assert!(path_valid("res/img/a.g4"));
        assert!(path_valid("a/b/c/d"));
        assert!(!path_valid("a/b/c/d/e"));
        assert!(!path_valid("../x"));
        assert!(!path_valid("./x"));
        assert!(!path_valid("a//b"));
        assert!(!path_valid("/a"));
        assert!(!path_valid(""));
        assert!(!path_valid("a\\b"));
        assert!(!path_valid(&"x".repeat(49)));
        assert!(path_valid(&"x".repeat(48)));
        assert!(path_valid("..a"));
    }

    #[test]
    fn host_names() {
        assert_eq!(pair_host_name("DESKTOP-AB12"), "DESKTOP-AB12");
        assert_eq!(pair_host_name("小明的电脑"), "?????");
        assert_eq!(pair_host_name("pc-小明"), "pc-??");
        assert_eq!(pair_host_name("a\tb"), "a?b");
        assert_eq!(pair_host_name("  "), "PicoLink");
        assert_eq!(pair_host_name(&"x".repeat(40)).len(), 32);
        assert_eq!(pair_host_name("Mac.local"), "Mac.local");
    }
}
