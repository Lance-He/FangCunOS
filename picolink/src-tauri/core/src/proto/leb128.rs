//! 无符号 LEB128（协议 3.4：run 用 LEB128，最多 5 字节）。

/// LEB128 最多 5 字节（能表示到 u32 范围以上一点，协议只允许这么多）。
pub const MAX_BYTES: usize = 5;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Leb128Error {
    /// 数据在一个值的中途结束
    Truncated,
    /// 超过 5 字节
    TooLong,
    /// 值超出 u32
    Overflow,
}

/// 从 `data[pos..]` 读一个值，返回 (值, 用掉的字节数)。
pub fn read_u32(data: &[u8], pos: usize) -> Result<(u32, usize), Leb128Error> {
    let mut value: u64 = 0;
    for i in 0..MAX_BYTES {
        let Some(&b) = data.get(pos + i) else {
            return Err(Leb128Error::Truncated);
        };
        value |= u64::from(b & 0x7F) << (7 * i);
        if b & 0x80 == 0 {
            if value > u64::from(u32::MAX) {
                return Err(Leb128Error::Overflow);
            }
            return Ok((value as u32, i + 1));
        }
    }
    Err(Leb128Error::TooLong)
}

/// 编码（测试和工具用）。
pub fn write_u32(mut v: u32, out: &mut Vec<u8>) {
    loop {
        let b = (v & 0x7F) as u8;
        v >>= 7;
        if v == 0 {
            out.push(b);
            return;
        }
        out.push(b | 0x80);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn single_byte_values() {
        assert_eq!(read_u32(&[0x00], 0), Ok((0, 1)));
        assert_eq!(read_u32(&[0x01], 0), Ok((1, 1)));
        assert_eq!(read_u32(&[0x7F], 0), Ok((127, 1)));
    }

    #[test]
    fn multi_byte_values() {
        assert_eq!(read_u32(&[0x80, 0x01], 0), Ok((128, 2)));
        assert_eq!(read_u32(&[0xE5, 0x8E, 0x26], 0), Ok((624_485, 3)));
        // 684 * 1216 = 831744
        let mut v = Vec::new();
        write_u32(831_744, &mut v);
        assert_eq!(read_u32(&v, 0), Ok((831_744, v.len())));
    }

    #[test]
    fn reads_at_offset() {
        assert_eq!(read_u32(&[0xFF, 0x80, 0x01, 0x05], 1), Ok((128, 2)));
    }

    #[test]
    fn u32_max_takes_five_bytes() {
        let mut v = Vec::new();
        write_u32(u32::MAX, &mut v);
        assert_eq!(v, [0xFF, 0xFF, 0xFF, 0xFF, 0x0F]);
        assert_eq!(read_u32(&v, 0), Ok((u32::MAX, 5)));
    }

    #[test]
    fn non_canonical_padding_is_accepted_within_five_bytes() {
        // 1 写成 0x81 0x80 0x00：仍是 3 字节以内，按值解码
        assert_eq!(read_u32(&[0x81, 0x80, 0x00], 0), Ok((1, 3)));
    }

    #[test]
    fn errors() {
        assert_eq!(read_u32(&[], 0), Err(Leb128Error::Truncated));
        assert_eq!(read_u32(&[0x80], 0), Err(Leb128Error::Truncated));
        assert_eq!(read_u32(&[0x80, 0x80, 0x80, 0x80, 0x80, 0x01], 0), Err(Leb128Error::TooLong));
        assert_eq!(read_u32(&[0xFF, 0xFF, 0xFF, 0xFF, 0x1F], 0), Err(Leb128Error::Overflow));
        assert_eq!(read_u32(&[0x01], 1), Err(Leb128Error::Truncated));
    }

    #[test]
    fn roundtrip() {
        for v in [0u32, 1, 127, 128, 255, 16_383, 16_384, 2_097_151, 2_097_152, 268_435_455, 268_435_456, u32::MAX] {
            let mut b = Vec::new();
            write_u32(v, &mut b);
            assert_eq!(read_u32(&b, 0), Ok((v, b.len())), "value {v}");
        }
    }
}
