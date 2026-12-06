import struct

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
start = 0x59A26
n = 0x260

with open(p, "rb") as f:
    f.seek(start)
    d = f.read(n)

for i in range(0, n, 16):
    hexs = " ".join(f"{b:02x}" for b in d[i:i+16])
    asc = "".join(chr(b) if 32 <= b < 127 else "." for b in d[i:i+16])
    print(f"{start+i:06x}  {hexs:<48}  {asc}")

print("\npackage-file at:", [hex(start + i) for i in range(n) if d.startswith(b"package-file", i)])
