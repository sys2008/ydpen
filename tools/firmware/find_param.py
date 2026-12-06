import mmap, re

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

# 1. 找 mtdparts / 分区命令行
for needle in [b"mtdparts", b"userdata", b"wipe", b"mkfs", b"format("]:
    hits = []
    s = 0
    while True:
        i = mm.find(needle, s)
        if i < 0:
            break
        hits.append(i)
        s = i + 1
        if len(hits) >= 8:
            break
    print(f"\n[{needle.decode()}] {len(hits)} hits")
    for i in hits[:4]:
        ctx = mm[max(0, i-200):i+300].decode("utf-8", "replace")
        ctx = re.sub(r"[^\x20-\x7e\n\r]+", " ", ctx)
        print(f"  @0x{i:x}: ...{ctx.strip()[:400]}...")

mm.close()
