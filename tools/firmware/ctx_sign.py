import mmap, re

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

def ctx(pos, before=600, after=900, label=""):
    print(f"\n===== {label} @0x{pos:x} =====")
    chunk = mm[max(0, pos - before):pos + after]
    txt = re.sub(rb"[^\x20-\x7e\n\r]+", b" | ", chunk).decode("utf-8", "replace")
    print(txt)

ctx(0x549A6E, label="verify_signature")
ctx(0x50717C, before=400, after=400, label="Checksum failed / verify_file_md5")
ctx(0x610C17, before=800, after=1400, label="rkupdate / install")

# Does the OTA client reference 'sha' at all?
print("\n===== 'sha' string occurrences near OTA client =====")
s = 0x500000
while True:
    i = mm.find(b"sha", s)
    if i < 0 or i > 0x520000:
        break
    print(f"  0x{i:x}  {mm[i:i+20]!r}")
    s = i + 1

mm.close()
