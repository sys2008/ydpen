import struct, mmap

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
PATCH = 0x85CE195F

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    size = len(mm)

    print("=== ext4 superblock scan ===")
    print(f"{'fs_start':>14}{'sb_off':>14}{'blocks':>14}{'blk_size':>10}{'inodes':>12}  volume")
    found = []
    pos = 0
    while True:
        i = mm.find(b"\x53\xef", pos)
        if i < 0:
            break
        pos = i + 1
        sb = i - 0x38
        fs = sb - 1024
        if fs < 0 or fs + 1024 > size:
            continue
        if fs % 1024 != 0:
            continue
        try:
            inodes, blocks_lo = struct.unpack_from("<II", mm, sb)
            log_bs, = struct.unpack_from("<I", mm, sb + 0x18)
            blocks_hi, = struct.unpack_from("<I", mm, sb + 0x150)
            vol = mm[sb + 0x78:sb + 0x88].split(b"\x00")[0]
        except Exception:
            continue
        if not (0 <= log_bs <= 6):
            continue
        if not (1 <= inodes < 50_000_000):
            continue
        blocks = blocks_lo | (blocks_hi << 32)
        blk = 1024 << log_bs
        if blocks == 0 or blocks * blk > size * 4:
            continue
        try:
            vol_s = vol.decode("utf-8")
        except Exception:
            vol_s = repr(vol)
        found.append((fs, sb, blocks, blk, inodes, vol_s))
        print(f"{fs:>14}{sb:>14}{blocks:>14}{blk:>10}{inodes:>12}  {vol_s}")

    print(f"\ntotal candidates: {len(found)}")
    print("\n=== which fs contains the patch? ===")
    for fs, sb, blocks, blk, inodes, vol in found:
        end = fs + blocks * blk
        if fs <= PATCH < end:
            print(f"  fs_start=0x{fs:x}  end=0x{end:x}  size={(end-fs)/1024/1024:.1f} MB  vol={vol}")
            print(f"  patch offset inside: 0x{PATCH-fs:x}")

    mm.close()
