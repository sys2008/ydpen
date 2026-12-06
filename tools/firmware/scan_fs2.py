import mmap, struct

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
PATCH = 0x85CE195F

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    size = len(mm)

    print("=== UBI / UBIFS / squashfs / JFFS2 scan ===")
    checks = [
        ("UBI#", b"UBI#"),
        ("UBI!", b"UBI!"),
        ("UBIFS super (0x06101831)", b"\x31\x18\x10\x06"),
        ("hsqs", b"hsqs"),
        ("sqsh", b"sqsh"),
        ("JFFS2 (0x1985)", b"\x85\x19"),
    ]
    for label, magic in checks:
        hits = []
        pos = 0
        while True:
            i = mm.find(magic, pos)
            if i < 0: break
            pos = i + 1
            hits.append(i)
            if len(hits) >= 40: break
        near = [h for h in hits if 0x80000000 <= h <= 0x8A000000]
        print(f"\n[{label}] hits={len(hits)}  in 0x80000000-0x8A000000: {[hex(h) for h in near[:20]]}")

    print("\n=== validate squashfs at 0x8949daaa / 0x8949dab9 ===")
    for base in (0x8949DAAA, 0x8949DAB9):
        if mm[base:base+4] in (b"hsqs", b"sqsh"):
            bs = struct.unpack_from("<I", mm, base + 12)[0]
            comp = struct.unpack_from("<H", mm, base + 20)[0]
            major = struct.unpack_from("<H", mm, base + 28)[0]
            minor = struct.unpack_from("<H", mm, base + 30)[0]
            bytes_used = struct.unpack_from("<Q", mm, base + 40)[0]
            print(f"  0x{base:x}: magic={mm[base:base+4]!r} block_size={bs} comp={comp} ver={major}.{minor} bytes_used={bytes_used}")

    print("\n=== validate UBIFS at candidates ===")
    pos = 0
    while True:
        i = mm.find(b"\x31\x18\x10\x06", pos)
        if i < 0: break
        pos = i + 1
        if not (0x80000000 <= i <= 0x8A000000):
            continue
        # UBIFS superblock node: magic, crc, sqnum, len, node_type, ...
        try:
            crc, sqnum, ln, ntype = struct.unpack_from("<IIII", mm, i + 4)
            print(f"  0x{i:x}: crc=0x{crc:08x} sqnum={sqnum} len={ln} type={ntype}")
        except Exception:
            pass

    print("\n=== all 0x53ef hits with fields (no filter) ===")
    pos = 0
    while True:
        i = mm.find(b"\x53\xef", pos)
        if i < 0: break
        pos = i + 1
        sb = i - 0x38
        if sb < 0: continue
        inodes = struct.unpack_from("<I", mm, sb)[0]
        blocks = struct.unpack_from("<I", mm, sb + 4)[0]
        log_bs = struct.unpack_from("<I", mm, sb + 0x18)[0]
        isz = struct.unpack_from("<H", mm, sb + 0x58)[0]
        print(f"  hit=0x{i:x} fs=0x{sb-1024:x} inodes={inodes} blocks={blocks} log_bs={log_bs} inode_size={isz}")

    mm.close()
