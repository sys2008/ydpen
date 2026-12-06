import struct

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"
rkaf = 0x59A26
PATCH = 0x85CE195F

with open(p, "rb") as f:
    f.seek(rkaf)
    h = f.read(0x100)
    length = struct.unpack_from("<I", h, 4)[0]
    model = h[8:42].split(b"\x00")[0].decode("latin1")
    pid = h[42:72].split(b"\x00")[0].decode("latin1")
    mfr = h[72:128].split(b"\x00")[0].decode("latin1")
    num = struct.unpack_from("<I", h, 0x88)[0]
    print(f"RKAF @0x{rkaf:x}: length={length} ({length/1024/1024:.1f} MB) model={model!r} id={pid!r} mfr={mfr!r} parts={num}")

    print(f"\n{'#':<3}{'name':<16}{'file':<22}{'nand_size':>12}{'pos(sect)':>12}{'pos(bytes)':>14}{'data_off':>12}{'data_size':>12}{'end':>14}")
    total_end = 0
    for i in range(num):
        f.seek(rkaf + 0x8C + i * 0x70)
        e = f.read(0x70)
        name = e[0:32].split(b"\x00")[0].decode("latin1", "replace")
        fn = e[32:92].split(b"\x00")[0].decode("latin1", "replace")
        a, b, c, d = struct.unpack_from("<4I", e, 0x5C)
        # hypothesis: a=nand_size(sectors), b=pos(sectors), c=data_offset, d=data_size
        pos_bytes = b * 512
        end = c + d
        total_end = max(total_end, end)
        print(f"{i:<3}{name:<16}{fn:<22}{a:>12}{b:>12}{pos_bytes:>14}{c:>12}{d:>12}{end:>14}")
        if c <= PATCH < end:
            print(f"    >>> PATCH is inside {name} at image offset 0x{c:x} + 0x{PATCH-c:x}")

    print(f"\nmax end: 0x{total_end:x} ({total_end/1024/1024:.1f} MB), file size 2386360906")

    # Also test the other field order: a=pos, b=data_offset, c=data_size, d=?
    print("\n=== alternate interpretation: pos=a, data_off=b, data_size=c ===")
    for i in range(num):
        f.seek(rkaf + 0x8C + i * 0x70)
        e = f.read(0x70)
        name = e[0:32].split(b"\x00")[0].decode("latin1", "replace")
        a, b, c, d = struct.unpack_from("<4I", e, 0x5C)
        print(f"{i} {name:<16} a={a} b={b} c={c} d={d}  b*512=0x{b*512:x} c*512=0x{c*512:x}")
