import mmap, struct

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
PATCH = 0x85CE195F

MAGICS = {
    "ext4_sb(0x53ef)":      (b"\x53\xef", 0x38, 1024),
    "erofs(0xe0f5e1e2)":    (b"\xe2\xe1\xf5\xe0", 0, 1024),
    "squashfs(hsqs)":       (b"hsqs", 0, 0),
    "squashfs(sqsh)":       (b"sqsh", 0, 0),
    "f2fs(0xf2f52010)":     (b"\x10\x20\xf5\xf2", 0, 1024),
    "cramfs":               (b"\x45\x3d\xcd\x28", 0, 0),
    "sparse(0x3aff26ed)":   (b"\xed\x26\xff\x3a", 0, 0),
    "android_boot":         (b"ANDROID!", 0, 0),
    "gzip":                 (b"\x1f\x8b\x08", 0, 0),
    "lz4":                  (b"\x04\x22\x4d\x18", 0, 0),
    "zstd":                 (b"\x28\xb5\x2f\xfd", 0, 0),
    "xz":                   (b"\xfd7zXZ\x00", 0, 0),
    "bzip2":                (b"BZh", 0, 0),
    "dtb(0xd00dfeed)":      (b"\xed\xfe\x0d\xd0", 0, 0),
    "uboot(0x27051956)":    (b"\x56\x19\x05\x27", 0, 0),
}

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    size = len(mm)

    for label, (magic, delta, base) in MAGICS.items():
        hits = []
        pos = 0
        while True:
            i = mm.find(magic, pos)
            if i < 0:
                break
            pos = i + 1
            hits.append(i)
            if len(hits) >= 20:
                break
        near = [h for h in hits if abs(h - PATCH) < 0x40000000]
        print(f"\n[{label}] total<=20: {len(hits)}")
        for h in hits[:10]:
            print(f"   0x{h:x}" + ("   <-- near patch" if abs(h - PATCH) < 0x40000000 else ""))

    # inspect bytes before the patch to find a possible fs start
    print("\n=== 256 bytes at patch-0x100 ===")
    start = PATCH - 0x100
    d = mm[start:PATCH + 0x100]
    for i in range(0, len(d), 16):
        hexs = " ".join(f"{b:02x}" for b in d[i:i+16])
        asc = "".join(chr(b) if 32 <= b < 127 else "." for b in d[i:i+16])
        print(f"{start+i:08x}  {hexs:<48}  {asc}")

    mm.close()
