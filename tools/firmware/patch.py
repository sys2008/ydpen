import json, hashlib, os, shutil, sys

SRC = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
DST = r"C:\Users\33972\ydpen\img\patched.img"
RESP = r"C:\Users\33972\ydpen\response.json"
FAKE = r"C:\Users\33972\ydpen\fake-response.json"

OLD = b"302af1d80be1106586775350cc0a2c92  -"
PASSWORD = "ydpen2026"
NEW = (hashlib.md5((PASSWORD + "\n").encode()).hexdigest() + "  -").encode()
assert len(OLD) == len(NEW)

OFFSET = 0x85CE195F

print(f"password : {PASSWORD}")
print(f"old hash : {OLD.decode()}")
print(f"new hash : {NEW.decode()}")

# ---- 复制并打补丁 ----
print("\ncopying 2.2GB ...")
shutil.copyfile(SRC, DST)
with open(DST, "r+b") as f:
    f.seek(OFFSET)
    before = f.read(len(OLD))
    assert before == OLD, f"offset mismatch: {before!r}"
    f.seek(OFFSET)
    f.write(NEW)
    f.flush()
    os.fsync(f.fileno())
print("patched OK")

# ---- 重算校验 ----
with open(RESP, "r", encoding="utf-8") as f:
    data = json.load(f)
v = data["data"]["version"]
segs = json.loads(v["segmentMd5"]) if isinstance(v["segmentMd5"], str) else v["segmentMd5"]

md5 = hashlib.md5()
sha = hashlib.sha256()
seg_md5 = [hashlib.md5() for _ in segs]
seg_idx = 0
seg_end = segs[0]["endpos"]
pos = 0
size = 0

with open(DST, "rb") as f:
    while True:
        chunk = f.read(8 * 1024 * 1024)
        if not chunk:
            break
        size += len(chunk)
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

whole_md5 = md5.hexdigest()
whole_sha = sha.hexdigest()
print(f"\nnew size : {size}")
print(f"new md5  : {whole_md5}")
print(f"new sha  : {whole_sha}")

changed = [i for i, s in enumerate(segs) if seg_md5[i].hexdigest() != s["md5"]]
print(f"changed segments: {changed}")

# ---- 生成伪造响应 ----
for i, s in enumerate(segs):
    s["md5"] = seg_md5[i].hexdigest()

v["segmentMd5"] = json.dumps(segs, separators=(",", ":"))
v["md5sum"] = whole_md5
v["sha"] = whole_sha
v["fileSize"] = size
v["deltaUrl"] = "http://192.168.137.1:14514/patched.img"
v["bakUrl"] = "http://192.168.137.1:14514/patched.img"

with open(FAKE, "w", encoding="utf-8") as f:
    json.dump(data, f, ensure_ascii=False)
print(f"\nwrote {FAKE}")
