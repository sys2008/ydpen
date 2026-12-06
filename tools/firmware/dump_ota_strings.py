import mmap, re, sys

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

# dump printable strings in the OTA client region
start, end = 0x504000, 0x508000
chunk = mm[start:end]
strings = re.findall(rb"[\x20-\x7e]{4,}", chunk)

print(f"=== strings 0x{start:x} - 0x{end:x} ({len(strings)}) ===")
for s in strings:
    print(s.decode("utf-8", "replace"))

mm.close()
