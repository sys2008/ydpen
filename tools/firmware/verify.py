import json, hashlib, sys, os

img = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
resp = r"C:\Users\33972\ydpen\response.json"

with open(resp, "r", encoding="utf-8") as f:
    data = json.load(f)

v = data["data"]["version"]
segs = json.loads(v["segmentMd5"]) if isinstance(v["segmentMd5"], str) else v["segmentMd5"]

size = os.path.getsize(img)
print(f"file size : {size}")
print(f"declared  : {v['fileSize']}   {'OK' if size == v['fileSize'] else 'MISMATCH'}")

md5 = hashlib.md5()
sha = hashlib.sha256()
seg_md5 = [hashlib.md5() for _ in segs]
seg_idx = 0
seg_end = segs[0]["endpos"]
pos = 0

with open(img, "rb") as f:
    while True:
        chunk = f.read(8 * 1024 * 1024)
        if not chunk:
            break
        md5.update(chunk)
        sha.update(chunk)
        off = 0
        while off < len(chunk):
            if seg_idx >= len(segs):
                break
            take = min(len(chunk) - off, seg_end - pos)
            seg_md5[seg_idx].update(chunk[off:off + take])
            off += take
            pos += take
            if pos >= seg_end:
                seg_idx += 1
                if seg_idx < len(segs):
                    seg_end = segs[seg_idx]["endpos"]

print(f"\nwhole md5 : {md5.hexdigest()}")
print(f"declared  : {v['md5sum']}   {'OK' if md5.hexdigest() == v['md5sum'] else 'MISMATCH'}")
print(f"\nwhole sha : {sha.hexdigest()}")
print(f"declared  : {v['sha']}   {'OK' if sha.hexdigest() == v['sha'] else 'MISMATCH'}")

print(f"\nsegments  : {len(segs)}")
bad = 0
for i, s in enumerate(segs):
    got = seg_md5[i].hexdigest()
    ok = got == s["md5"]
    if not ok:
        bad += 1
        print(f"  seg {i}: MISMATCH got={got} want={s['md5']}")
print(f"segment result: {len(segs)-bad}/{len(segs)} OK")
