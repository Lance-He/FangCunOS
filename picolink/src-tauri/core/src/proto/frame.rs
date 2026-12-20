//! PLF1 帧头 + RLE4 解码（协议 3.4）。

use super::leb128::{self, Leb128Error};

pub const MAGIC: &[u8; 4] = b"PLF1";
pub const HEADER_LEN: usize = 16;
pub const ENC_RLE4: u8 = 1;
pub const FLAG_LOCKED: u8 = 0x01;
pub const FLAG_APP: u8 = 0x02;
/// 防御：帧尺寸上限（协议里是 684x1216，留些余量）
pub const MAX_PIXELS: usize = 4096 * 4096;

#[derive(Debug, Clone, PartialEq, Eq, thiserror::Error)]
pub enum FrameError {
    #[error("帧太短（{0} 字节）")]
    TooShort(usize),
    #[error("帧头不是 PLF1")]
    BadMagic,
    #[error("不支持的编码 {0}")]
    BadEncoding(u8),
    #[error("帧尺寸不对：{0}x{1}")]
    BadSize(u16, u16),
    #[error("灰度 {gray} 超过 15（偏移 {offset}）")]
    GrayOutOfRange { gray: u8, offset: usize },
    #[error("run 为 0（偏移 {0}）")]
    ZeroRun(usize),
    #[error("LEB128 超过 5 字节（偏移 {0}）")]
    Leb128TooLong(usize),
    #[error("LEB128 值溢出（偏移 {0}）")]
    Leb128Overflow(usize),
    #[error("数据在记录中途结束（偏移 {0}）")]
    Truncated(usize),
    #[error("像素总数不对：期望 {expected}，实际至少 {got}")]
    CountMismatch { expected: usize, got: usize },
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FrameHeader {
    pub width: u16,
    pub height: u16,
    pub frame_id: u32,
    pub encoding: u8,
    pub flags: u8,
}

impl FrameHeader {
    pub fn locked(&self) -> bool {
        self.flags & FLAG_LOCKED != 0
    }
    pub fn app_running(&self) -> bool {
        self.flags & FLAG_APP != 0
    }
}

#[derive(Debug, Clone)]
pub struct Frame {
    pub header: FrameHeader,
    /// 每像素一字节，0（黑）..15（白），行主序
    pub pixels: Vec<u8>,
}

pub fn parse_header(data: &[u8]) -> Result<FrameHeader, FrameError> {
    if data.len() < HEADER_LEN {
        return Err(FrameError::TooShort(data.len()));
    }
    if &data[0..4] != MAGIC {
        return Err(FrameError::BadMagic);
    }
    let u16_at = |o: usize| u16::from_le_bytes([data[o], data[o + 1]]);
    let width = u16_at(4);
    let height = u16_at(6);
    let frame_id = u32::from_le_bytes([data[8], data[9], data[10], data[11]]);
    let encoding = data[12];
    let flags = data[13];
    if encoding != ENC_RLE4 {
        return Err(FrameError::BadEncoding(encoding));
    }
    if width == 0 || height == 0 || usize::from(width) * usize::from(height) > MAX_PIXELS {
        return Err(FrameError::BadSize(width, height));
    }
    Ok(FrameHeader { width, height, frame_id, encoding, flags })
}

/// 解码 RLE4：`[u8 gray][LEB128 run]` 记录，run 之和必须正好等于 `total`。
pub fn decode_rle4(data: &[u8], total: usize) -> Result<Vec<u8>, FrameError> {
    decode_rle4_at(data, total, 0)
}

/// `base` 只用于错误信息里的偏移（相对整个帧）。
fn decode_rle4_at(data: &[u8], total: usize, base: usize) -> Result<Vec<u8>, FrameError> {
    let mut out = Vec::with_capacity(total);
    let mut pos = 0;
    while pos < data.len() {
        let gray = data[pos];
        if gray > 15 {
            return Err(FrameError::GrayOutOfRange { gray, offset: base + pos });
        }
        let run_at = pos + 1;
        let (run, used) = leb128::read_u32(data, run_at).map_err(|e| match e {
            Leb128Error::Truncated => FrameError::Truncated(base + pos),
            Leb128Error::TooLong => FrameError::Leb128TooLong(base + run_at),
            Leb128Error::Overflow => FrameError::Leb128Overflow(base + run_at),
        })?;
        if run == 0 {
            return Err(FrameError::ZeroRun(base + pos));
        }
        let run = run as usize;
        if out.len() + run > total {
            return Err(FrameError::CountMismatch { expected: total, got: out.len() + run });
        }
        out.resize(out.len() + run, gray);
        pos = run_at + used;
    }
    if out.len() != total {
        return Err(FrameError::CountMismatch { expected: total, got: out.len() });
    }
    Ok(out)
}

/// 解析整帧（帧头 + RLE4）。任何错误都表示这一帧要丢弃。
pub fn parse_frame(data: &[u8]) -> Result<Frame, FrameError> {
    let header = parse_header(data)?;
    let total = usize::from(header.width) * usize::from(header.height);
    let pixels = decode_rle4_at(&data[HEADER_LEN..], total, HEADER_LEN)?;
    Ok(Frame { header, pixels })
}

/// 编码（测试用；设备端的参照行为：合并相邻同色）。
pub fn encode_rle4(pixels: &[u8]) -> Vec<u8> {
    let mut out = Vec::new();
    let mut i = 0;
    while i < pixels.len() {
        let g = pixels[i];
        let mut j = i + 1;
        while j < pixels.len() && pixels[j] == g {
            j += 1;
        }
        out.push(g);
        leb128::write_u32((j - i) as u32, &mut out);
        i = j;
    }
    out
}

pub fn build_frame(w: u16, h: u16, id: u32, flags: u8, pixels: &[u8]) -> Vec<u8> {
    let mut v = Vec::with_capacity(HEADER_LEN + pixels.len() / 8);
    v.extend_from_slice(MAGIC);
    v.extend_from_slice(&w.to_le_bytes());
    v.extend_from_slice(&h.to_le_bytes());
    v.extend_from_slice(&id.to_le_bytes());
    v.push(ENC_RLE4);
    v.push(flags);
    v.extend_from_slice(&0u16.to_le_bytes());
    v.extend_from_slice(&encode_rle4(pixels));
    v
}

#[cfg(test)]
mod tests {
    use super::*;

    fn header(w: u16, h: u16, id: u32, enc: u8, flags: u8) -> Vec<u8> {
        let mut v = Vec::new();
        v.extend_from_slice(b"PLF1");
        v.extend_from_slice(&w.to_le_bytes());
        v.extend_from_slice(&h.to_le_bytes());
        v.extend_from_slice(&id.to_le_bytes());
        v.push(enc);
        v.push(flags);
        v.extend_from_slice(&[0, 0]);
        v
    }

    #[test]
    fn decodes_full_size_frame() {
        let (w, h) = (684u16, 1216u16);
        let mut px = vec![15u8; 684 * 1216];
        for (i, p) in px.iter_mut().enumerate() {
            if (i / 684) % 100 < 10 {
                *p = ((i % 684) / 43) as u8;
            }
        }
        let data = build_frame(w, h, 42, FLAG_LOCKED | FLAG_APP, &px);
        let f = parse_frame(&data).unwrap();
        assert_eq!(f.header.width, 684);
        assert_eq!(f.header.height, 1216);
        assert_eq!(f.header.frame_id, 42);
        assert!(f.header.locked());
        assert!(f.header.app_running());
        assert_eq!(f.pixels, px);
    }

    #[test]
    fn single_record_covers_whole_frame() {
        let mut d = header(684, 1216, 1, 1, 0);
        d.push(7);
        leb128::write_u32(684 * 1216, &mut d);
        let f = parse_frame(&d).unwrap();
        assert!(f.pixels.iter().all(|&p| p == 7));
        assert!(!f.header.locked());
    }

    #[test]
    fn adjacent_same_gray_records_are_allowed() {
        // 协议：编码时不要求相邻记录灰度不同
        let d = [3u8, 2, 3, 2];
        assert_eq!(decode_rle4(&d, 4).unwrap(), vec![3, 3, 3, 3]);
    }

    #[test]
    fn rejects_short_header() {
        assert_eq!(parse_frame(b"PLF1\x01").unwrap_err(), FrameError::TooShort(5));
        assert_eq!(parse_frame(&[]).unwrap_err(), FrameError::TooShort(0));
    }

    #[test]
    fn rejects_bad_magic() {
        let mut d = header(2, 2, 1, 1, 0);
        d[3] = b'2';
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::BadMagic);
    }

    #[test]
    fn rejects_unknown_encoding() {
        let d = header(2, 2, 1, 2, 0);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::BadEncoding(2));
    }

    #[test]
    fn rejects_zero_size() {
        let d = header(0, 2, 1, 1, 0);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::BadSize(0, 2));
    }

    #[test]
    fn rejects_gray_over_15() {
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[16, 4]);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::GrayOutOfRange { gray: 16, offset: 16 });
    }

    #[test]
    fn rejects_zero_run() {
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[1, 2, 5, 0, 1, 2]);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::ZeroRun(18));
    }

    #[test]
    fn rejects_leb128_over_5_bytes() {
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[1, 0x84, 0x80, 0x80, 0x80, 0x80, 0x00]);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::Leb128TooLong(17));
    }

    #[test]
    fn rejects_leb128_overflow() {
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[1, 0xFF, 0xFF, 0xFF, 0xFF, 0x1F]);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::Leb128Overflow(17));
    }

    #[test]
    fn rejects_truncated_record() {
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[1, 2, 4]); // 第二条记录没有 run
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::Truncated(18));
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[1, 0x82]); // run 的 LEB128 没写完
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::Truncated(16));
    }

    #[test]
    fn rejects_sum_too_small() {
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[1, 3]);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::CountMismatch { expected: 4, got: 3 });
    }

    #[test]
    fn rejects_empty_payload() {
        let d = header(2, 2, 1, 1, 0);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::CountMismatch { expected: 4, got: 0 });
    }

    #[test]
    fn rejects_sum_too_large_and_records_past_end() {
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[1, 5]);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::CountMismatch { expected: 4, got: 5 });
        // 记录不跨帧：和已经够了，后面还有记录也算错
        let mut d = header(2, 2, 1, 1, 0);
        d.extend_from_slice(&[1, 4, 2, 1]);
        assert_eq!(parse_frame(&d).unwrap_err(), FrameError::CountMismatch { expected: 4, got: 5 });
    }

    #[test]
    fn huge_run_does_not_allocate() {
        let mut d = header(2, 2, 1, 1, 0);
        d.push(0);
        leb128::write_u32(u32::MAX, &mut d);
        assert!(matches!(parse_frame(&d).unwrap_err(), FrameError::CountMismatch { .. }));
    }

    #[test]
    fn encode_merges_runs() {
        let e = encode_rle4(&[1, 1, 1, 2, 2, 1]);
        assert_eq!(e, vec![1, 3, 2, 2, 1, 1]);
        assert_eq!(decode_rle4(&e, 6).unwrap(), vec![1, 1, 1, 2, 2, 1]);
    }
}
