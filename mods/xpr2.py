"""DDS / PS3 'p3R' textures -> Xbox 360 XPR2 (single mip level, tiled), for the mod builder."""
import struct

def _tiled_offset_2d(x, y, width, bpb):
    # Xenos 2D tiling (same as runtime_latest/xenos.cpp TiledOffset2D), result in blocks
    aligned = (width + 31) & ~31
    log_bpp = (bpb >> 2) + ((bpb >> 1) >> (bpb >> 2))
    macro = ((x >> 5) + (y >> 5) * (aligned >> 5)) << (log_bpp + 7)
    micro = ((x & 7) + ((y & 6) << 2)) << log_bpp
    off = macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 8) << (3 + log_bpp)) + ((y & 1) << 4)
    return (((off & ~511) << 3) + ((off & 448) << 2) + (off & 63) + ((y & 16) << 7) +
            (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >> log_bpp

# DDS kind -> (xenos format, endian, swizzle dword3, block width, bytes per block)
_FORMATS = {
    'DXT1': (18, 1, 0xD10, 4, 8),
    'DXT3': (19, 1, 0xD10, 4, 16),
    'DXT5': (20, 1, 0xD10, 4, 16),
    'ARGB8': (6, 2, 0xC14, 1, 4),
    'L8': (2, 0, 0xFF8, 1, 1),     # k_8, replicate R into RGB, alpha 1
    'A8': (2, 0, 0x6DB, 1, 1),     # k_8 as alpha only (rgb 0... swizzle per channel: x=0? kept simple)
}

def dds_info(b):
    """b: DDS or p3R bytes. Returns (kind, width, height, mips, data_offset, cubemap)."""
    if b[:4] not in (b'DDS ', b'p3R\x02'):
        raise ValueError('not a DDS/p3R texture')
    h, w, mips = struct.unpack_from('<I', b, 12)[0], struct.unpack_from('<I', b, 16)[0], struct.unpack_from('<I', b, 28)[0]
    pf_flags, cc, bits = struct.unpack_from('<I', b, 80)[0], b[84:88], struct.unpack_from('<I', b, 88)[0]
    rmask, gmask, bmask, amask = struct.unpack_from('<4I', b, 92)
    caps2 = struct.unpack_from('<I', b, 112)[0]
    if pf_flags & 4:
        kind = cc.decode('latin1')
    elif bits == 32 and (rmask, gmask, bmask, amask) == (0xFF0000, 0xFF00, 0xFF, 0xFF000000):
        kind = 'ARGB8'
    elif bits == 8:
        kind = 'A8' if (pf_flags & 2) and not (pf_flags & 0x20000) else 'L8'
    else:
        kind = f'rgb{bits}'
    return kind, w, h, max(mips, 1), 128, bool(caps2 & 0x200)

def convertible(b):
    try:
        kind, w, h, mips, off, cube = dds_info(b)
    except ValueError:
        return False
    return kind in ('DXT1', 'DXT3', 'DXT5', 'ARGB8') and not cube and w <= 4096 and h <= 4096

def to_xpr2(b):
    kind, w, h, mips, off, cube = dds_info(b)
    fmt, endian, swz, bw, bpb = _FORMATS[kind]
    bx_n, by_n = (w + bw - 1) // bw, (h + bw - 1) // bw
    pitch_blocks = (bx_n + 31) & ~31
    rows = (by_n + 31) & ~31
    size = (pitch_blocks * rows * bpb + 4095) & ~4095
    src = b[off:off + bx_n * by_n * bpb]
    if len(src) < bx_n * by_n * bpb:
        raise ValueError('truncated texture data')
    out = bytearray(size)
    for by in range(by_n):
        row = src[by * bx_n * bpb:(by + 1) * bx_n * bpb]
        for bx in range(bx_n):
            blk = row[bx * bpb:(bx + 1) * bpb]
            if endian == 1:   # 8in16: swap bytes of each 16-bit word
                blk = bytes(blk[i ^ 1] for i in range(bpb))
            elif endian == 2: # 8in32
                blk = bytes(blk[(i & ~3) + 3 - (i & 3)] for i in range(bpb))
            d = _tiled_offset_2d(bx, by, pitch_blocks, bpb) * bpb
            out[d:d + bpb] = blk
    pitch_field = (pitch_blocks * bw) // 32
    fetch = [0x80000002 | (pitch_field << 22), fmt | (endian << 6), (w - 1) | ((h - 1) << 13), swz, 0, 0x200]
    # XPR2 header (big endian): magic, header size, data size, resource count; one TX2D resource named "strName"
    hdr = bytearray(b'XPR2' + struct.pack('>III', 0x54, size, 1))
    hdr += b'TX2D' + struct.pack('>III', 0x20, 0x34, 0x18)
    hdr += b'\0\0\0\0' + b'strName\0'
    tex = struct.pack('>7I', 3, 1, 0, 0, 0, 0xFFFF0000, 0xFFFF0000) + struct.pack('>6I', *fetch)
    hdr += tex
    assert len(hdr) == 12 + 0x54, len(hdr)
    return bytes(hdr) + bytes(out)
