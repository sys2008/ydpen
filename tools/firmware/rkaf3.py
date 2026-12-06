import struct

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
rkaf = 0x59A26
base = 0x8C
E = 0x70

print(f"{'#':<3}{'name':<20}{'file':<26}{'pos':>12}{'offset':>14}{'size':>14}")
with open(p, "rb") as f:
    f.seek(rkaf + base)
    for i in range(48):
        e = f.read(E)
        if len(e) < E:
            break
        name = e[0:32].split(b"\x00")[0].decode("latin1", "replace")
        fn = e[32:92].split(b"\x00")[0].decode("latin1", "replace")
        if not name or not all(32 <= ord(c) < 127 for c in name):
            break
        nand, pos, doff, dsize = struct.unpack_from("<4I", e, 0x5C)
        print(f"{i:<3}{name:<20}{fn:<26}{pos:>12}{doff:>14}{dsize:>14}")
