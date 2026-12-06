import mmap, re

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

# Look for install/update scripts and verification logic around install.img / recovery
needles = [
    b"verify_file", b"md5sum", b"sha256", b"check_file",
    b"rkupdate", b"updateEngine", b"install.img",
    b"package-file", b"recovery", b"flash_image",
]

for n in needles:
    hits = []
    s = 0
    while True:
        i = mm.find(n, s)
        if i < 0:
            break
        hits.append(i)
        s = i + 1
        if len(hits) >= 8:
            break
    print(f"\n[{n.decode()}] {len(hits)} hits: {[hex(h) for h in hits]}")

# The Adups/abupdate client strings around verify_file
i = mm.find(b"verify_file")
if i > 0:
    print("\n===== context around verify_file =====")
    chunk = mm[max(0, i - 800):i + 1200]
    txt = re.sub(rb"[^\x20-\x7e\n\r]+", b" | ", chunk).decode("utf-8", "replace")
    print(txt)

mm.close()
