import mmap, re

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
NAME_POS = 0x85D643A6
PATCH = 0x85CE195F

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

print("=== context around 'adbd_auth.sh' filename ===")
start = NAME_POS - 0x160
end = NAME_POS + 0x160
d = mm[start:end]
for i in range(0, len(d), 16):
    hexs = " ".join(f"{b:02x}" for b in d[i:i+16])
    asc = "".join(chr(b) if 32 <= b < 127 else "." for b in d[i:i+16])
    print(f"{start+i:08x}  {hexs:<48}  {asc}")

print("\n=== archive magics ===")
for label, magic in [
    ("cpio newc 070701", b"070701"),
    ("cpio crc 070702", b"070702"),
    ("tar ustar", b"ustar"),
    ("ar", b"!<arch>"),
    ("zip", b"PK\x03\x04"),
    ("7z", b"7z\xbc\xaf\x27\x1c"),
]:
    hits = []
    pos = 0
    while True:
        i = mm.find(magic, pos)
        if i < 0: break
        pos = i + 1
        hits.append(i)
        if len(hits) >= 10: break
    print(f"  {label:<20} hits={len(hits)} {[hex(h) for h in hits[:6]]}")

print("\n=== strings near patch (2KB before) ===")
chunk = mm[PATCH-0x800:PATCH]
for s in re.findall(rb"[\x20-\x7e]{6,}", chunk):
    print("  ", s.decode("utf-8", "replace"))

mm.close()
