pub mod upk {
    use flate2::Compression;
    use flate2::read::ZlibDecoder;
    use flate2::write::ZlibEncoder;
    use std::io::{Read, Write};

    pub const UPK_MAGIC: u32 = 2653586369; // 0x9E2A83C1
    const VALID_BLK_SZ: [u32; 6] = [32768, 65536, 131072, 262144, 524288, 1048576];
    // Matches the package loader's logical-image limit. Relocated movie exports
    // can legitimately grow the final chunk beyond the old 50 MB heuristic.
    pub const MAX_CHUNK_SIZE: u32 = 512 * 1024 * 1024;

    #[derive(Debug)]
    pub enum UpkError {
        Io(std::io::Error),
        InvalidMagic,
        InvalidBlockSize,
        DecompressionFailed,
        OutOfBounds,
        OversizedChunk,
    }

    impl From<std::io::Error> for UpkError {
        fn from(err: std::io::Error) -> Self {
            UpkError::Io(err)
        }
    }

    pub fn zlib_compress(data: &[u8], level: u32) -> Result<Vec<u8>, UpkError> {
        let comp_level = match level {
            0 => Compression::none(),
            1..=3 => Compression::fast(),
            9 => Compression::best(),
            _ => Compression::default(),
        };
        let mut encoder = ZlibEncoder::new(Vec::new(), comp_level);
        encoder.write_all(data)?;
        Ok(encoder.finish()?)
    }

    pub fn zlib_decompress(data: &[u8]) -> Result<Vec<u8>, UpkError> {
        let mut decoder = ZlibDecoder::new(data);
        let mut out = Vec::new();
        decoder.read_to_end(&mut out)?;
        Ok(out)
    }

    pub fn compress_sub(data: &[u8], target: usize) -> Result<Vec<u8>, UpkError> {
        let mut best_comp = zlib_compress(data, 9)?;
        if best_comp.len() <= target {
            return Ok(best_comp);
        }

        let levels = [6, 3, 1];
        for level in levels {
            let comp = zlib_compress(data, level)?;
            if comp.len() < best_comp.len() {
                best_comp = comp;
            }
            if best_comp.len() <= target {
                break;
            }
        }
        Ok(best_comp)
    }

    #[inline]
    pub fn read_u32(buf: &[u8], off: usize) -> u32 {
        u32::from_le_bytes(buf[off..off + 4].try_into().unwrap())
    }

    #[inline]
    pub fn write_u32(buf: &mut [u8], off: usize, val: u32) {
        buf[off..off + 4].copy_from_slice(&val.to_le_bytes());
    }

    pub fn decomp_chunk_at(
        file_bytes: &[u8],
        chunk_pos: usize,
    ) -> Result<(Vec<u8>, u32, usize), UpkError> {
        if chunk_pos
            .checked_add(16)
            .is_none_or(|end| end > file_bytes.len())
        {
            return Err(UpkError::OutOfBounds);
        }

        let magic = read_u32(file_bytes, chunk_pos);
        if magic != UPK_MAGIC {
            return Err(UpkError::InvalidMagic);
        }

        let blk_sz = read_u32(file_bytes, chunk_pos + 4);
        let unc_tot = read_u32(file_bytes, chunk_pos + 12);

        if !VALID_BLK_SZ.contains(&blk_sz) || unc_tot == 0 {
            return Err(UpkError::InvalidBlockSize);
        }
        if unc_tot > MAX_CHUNK_SIZE {
            return Err(UpkError::OversizedChunk);
        }

        let length = unc_tot.div_ceil(blk_sz) as usize;
        let header_end = chunk_pos + 16 + length * 8;

        if header_end > file_bytes.len() {
            return Err(UpkError::OutOfBounds);
        }

        let compressed_end = header_end
            .checked_add(read_u32(file_bytes, chunk_pos + 8) as usize)
            .filter(|end| *end <= file_bytes.len())
            .ok_or(UpkError::OutOfBounds)?;

        let mut decompressed = Vec::with_capacity(unc_tot as usize);
        let mut offset = header_end;

        for i in 0..length {
            let size = read_u32(file_bytes, chunk_pos + 16 + i * 8) as usize;
            let declared = read_u32(file_bytes, chunk_pos + 20 + i * 8);
            let expected = blk_sz.min(unc_tot - i as u32 * blk_sz);
            if size == 0 || declared != expected {
                return Err(UpkError::InvalidBlockSize);
            }
            let end = offset
                .checked_add(size)
                .filter(|end| *end <= compressed_end)
                .ok_or(UpkError::OutOfBounds)?;
            // Bound each inflate operation too: malformed data must not expand
            // beyond its declared block size, even inside an allowed chunk.
            let mut dec = Vec::with_capacity(expected as usize);
            ZlibDecoder::new(&file_bytes[offset..end])
                .take(expected as u64 + 1)
                .read_to_end(&mut dec)
                .map_err(|_| UpkError::DecompressionFailed)?;
            if dec.len() != expected as usize {
                return Err(UpkError::DecompressionFailed);
            }
            decompressed.extend_from_slice(&dec);
            offset = end;
        }
        if offset != compressed_end {
            return Err(UpkError::InvalidBlockSize);
        }

        Ok((decompressed, blk_sz, offset))
    }

    pub fn recomp_chunk_safely_padded(
        dec_bytes: &[u8],
        blk_sz: usize,
        target_file_size: Option<usize>,
    ) -> Result<Vec<u8>, UpkError> {
        let length = (dec_bytes.len() + blk_sz - 1) / blk_sz;
        let mut compressed_blocks = Vec::with_capacity(length);
        let mut uncompressed_sizes = Vec::with_capacity(length);

        for i in 0..length {
            let num1 = i * blk_sz;
            let num2 = blk_sz.min(dec_bytes.len() - num1);
            let slice = &dec_bytes[num1..num1 + num2];

            let comp = zlib_compress(slice, 9)?;
            uncompressed_sizes.push(slice.len() as u32);
            compressed_blocks.push(comp);
        }

        let mut total_comp_size: usize = compressed_blocks.iter().map(|b| b.len()).sum();
        let header_len = 16 + length * 8;

        let mut padding_required = 0;
        if let Some(target) = target_file_size {
            let current_size = header_len + total_comp_size;
            if current_size < target {
                padding_required = target - current_size;
                total_comp_size += padding_required;
            } else if current_size > target {
                return Err(UpkError::OversizedChunk);
            }
        }

        let mut out = vec![0u8; header_len + total_comp_size];

        write_u32(&mut out, 0, UPK_MAGIC);
        write_u32(&mut out, 4, blk_sz as u32);
        write_u32(&mut out, 8, total_comp_size as u32);
        write_u32(&mut out, 12, dec_bytes.len() as u32);

        let mut offset = header_len;
        for i in 0..length {
            let mut comp_len = compressed_blocks[i].len();

            // Inject the extra padding size entirely into the LAST block's header
            if i == length - 1 {
                comp_len += padding_required;
            }

            write_u32(&mut out, 16 + i * 8, comp_len as u32);
            write_u32(&mut out, 16 + i * 8 + 4, uncompressed_sizes[i]);

            out[offset..offset + compressed_blocks[i].len()].copy_from_slice(&compressed_blocks[i]);
            offset += compressed_blocks[i].len();
        }

        // The remaining zeroes at the end of 'out' natively serve as our safe padding
        Ok(out)
    }

    pub fn recomp_chunk(dec_bytes: &[u8], blk_sz: usize) -> Result<Vec<u8>, UpkError> {
        recomp_chunk_safely_padded(dec_bytes, blk_sz, None)
    }
}
