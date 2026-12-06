import struct

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
rkaf = 0x59A26

with open(p, "rb") as f:
    f.seek(rkaf)
    h = f.read(0x400)

length = struct.unpack_from("<I", h, 4)[0]
model = h[8:42].split(b"\x00")[0].decode("latin1")
pid = h[42:72].split(b"\x00")[0].decode("latin1")
mfr = h[72:128].split(b"\x00")[0].decode("latin1")
print(f"length={length}  model={model}  id={pid}  mfr={mfr}")

base = 0x80
E = 0x70
print(f"{'#':<3}{'name':<22}{'file':<26}{'offset':>14}{'size':>14}")

with open(p, "rb") as f:
    f.seek(rkaf + base)
    for i in range(64):
        e = f.read(E)
        if len(e) < E:
            break
        name = e[0:32].split(b"\x00")[0].decode("latin1", "replace")
        fn = e[32:92].split(b"\x00")[0].decode("latin1", "replace")
        if not name or not all(32 <= ord(c) < 127 for c in name):
            break
        pos, doff, dsize = struct.unpack_from("<3I", e, 0x60)
        print(f"{i:<3}{name:<22}{fn:<26}{doff:>14}{dsize:>14}")
