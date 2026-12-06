import mmap, struct

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
PATCH = 0x85CE195F

def u16(mm, o): return struct.unpack_from("<H", mm, o)[0]
def u32(mm, o): return struct.unpack_from("<I", mm, o)[0]
def u64(mm, o): return struct.unpack_from("<Q", mm, o)[0]

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    size = len(mm)

    print("=== GPT header ===")
    for off in (512, 1024, 0x400):
        if mm[off:off+8] == b"EFI PART":
            print(f"  EFI PART at 0x{off:x}")
        else:
            print(f"  no GPT at 0x{off:x}: {mm[off:off+8]!r}")

    print("\n=== strict ext4 superblock scan ===")
    hits = []
    pos = 0
    while True:
        i = mm.find(b"\x53\xef", pos)
        if i < 0:
            break
        pos = i + 1
        sb = i - 0x38
        fs = sb - 1024
        if fs < 0:
            continue
        inodes = u32(mm, sb)
        blocks = u32(mm, sb + 4)
        log_bs = u32(mm, sb + 0x18)
        inode_size = u16(mm, sb + 0x58)
        state = u16(mm, sb + 0x3A)
        rev = u32(mm, sb + 0x4C)
        vol = mm[sb+0x78:sb+0x88]
        if not (0 < inodes < 20_000_000): continue
        if not (0 < blocks < 20_000_000): continue
        if log_bs > 6: continue
        if inode_size not in (128, 256, 512, 1024): continue
        if state not in (1, 2, 4): continue
        if rev > 1: continue
        blk = 1024 << log_bs
        total = blocks * blk
        hits.append((fs, sb, inodes, blocks, blk, total, vol))
        print(f"  fs=0x{fs:x} sb=0x{sb:x} inodes={inodes} blocks={blocks} blk={blk} total={total/1024/1024:.1f}MB vol={vol!r}")

    print(f"\next4 candidates: {len(hits)}")
    for fs, sb, inodes, blocks, blk, total, vol in hits:
        if fs <= PATCH < fs + total:
            print(f"  >>> PATCH inside fs at 0x{fs:x} (offset 0x{PATCH-fs:x}) vol={vol!r}")

    print("\n=== strict erofs superblock scan ===")
    hits2 = []
    pos = 0
    while True:
        i = mm.find(b"\xe2\xe1\xf5\xe0", pos)
        if i < 0:
            break
        pos = i + 1
        sb = i
        if sb + 128 > size:
            continue
        blkszbits = mm[sb + 12]
        root_nid = u16(mm, sb + 14)
        inos = u64(mm, sb + 16)
        blocks = u32(mm, sb + 36)
        meta_blkaddr = u32(mm, sb + 40)
        vol = mm[sb+64:sb+80]
        if not (9 <= blkszbits <= 16): continue
        if root_nid == 0: continue
        if not (0 < inos < 20_000_000): continue
        if not (0 < blocks < 20_000_000): continue
        if meta_blkaddr == 0: continue
        hits2.append((sb, blkszbits, root_nid, inos, blocks, meta_blkaddr, vol))
        print(f"  sb=0x{sb:x} blkszbits={blkszbits} root_nid={root_nid} inos={inos} blocks={blocks} meta={meta_blkaddr} vol={vol!r}")

    print(f"\nerofs candidates: {len(hits2)}")
    for sb, blkszbits, root_nid, inos, blocks, meta, vol in hits2:
        fs = sb - 1024
        total = blocks << blkszbits
        if fs <= PATCH < fs + total:
            print(f"  >>> PATCH inside erofs at 0x{fs:x} (offset 0x{PATCH-fs:x}) vol={vol!r}")

    mm.close()
