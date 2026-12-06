import mmap, re, sys

p = r"C:\Users\33972\ydpen\img\NoezAn9H.img".replace("Noez", "NOez")

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

needles = [b"segmentMd5", b"checkVersion", b"deltaUrl", b"iotapi.abupdate.com",
           b"iotdown", b"signature", b"verify", b"pubkey", b"RSA"]

for n in needles:
    hits = []
    s = 0
    while True:
        i = mm.find(n, s)
        if i < 0:
            break
        hits.append(i)
        s = i + 1
        if len(hits) >= 5:
            break
    print(f"\n[{n.decode()}] {len(hits)} hits: {[hex(h) for h in hits]}")

# 定位 OTA 客户端：找 segmentMd5
i = mm.find(b"segmentMd5")
if i > 0:
    print("\n===== context around segmentMd5 =====")
    chunk = mm[max(0, i-1500):i+1500]
    txt = re.sub(rb"[^\x20-\x7e\n\r]+", b" ", chunk).decode("utf-8", "replace")
    print(txt)

mm.close()
