import struct, sys

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"

with open(p, "rb") as f:
    h = f.read(0x100)

magic = h[0:4]
if magic != b"RKFW":
    print("not RKFW"); sys.exit(1)

(size, version, code, loader_off, loader_size, image_off, image_size) = struct.unpack_from("<7I", h, 4)
print("=== RKFW header ===")
print(f"header size : {size}")
print(f"version     : 0x{version:08x}")
print(f"code        : {code}  ({code>>16}.{code&0xff})")
print(f"loader      : off=0x{loader_off:x} size={loader_size}")
print(f"image       : off=0x{image_off:x} size={image_size}")

with open(p, "rb") as f:
    f.seek(image_off)
    ah = f.read(0x200)

if ah[0:4] != b"RKAF":
    print("no RKAF at image_off, magic:", ah[0:4])
    sys.exit(1)

length, = struct.unpack_from("<I", ah, 4)
model = ah[8:8+34].split(b"\x00")[0].decode("latin1")
pid = ah[8+34:8+34+30].split(b"\x00")[0].decode("latin1")
mfr = ah[8+34+30:8+34+30+56].split(b"\x00")[0].decode("latin1")
num_parts, = struct.unpack_from("<I", ah, 0x88)

print("\n=== RKAF ===")
print(f"length   : {length}")
print(f"model    : {model}")
print(f"id       : {pid}")
print(f"maker    : {mfr}")
print(f"parts    : {num_parts}")

ENTRY = 0x70
base = 0x8C
print("\n=== partitions ===")
print(f"{'name':<20}{'file':<28}{'offset':>14}{'size':>14}")
with open(p, "rb") as f:
    f.seek(image_off + base)
    tbl = f.read(ENTRY * num_parts)

for i in range(num_parts):
    e = tbl[i*ENTRY:(i+1)*ENTRY]
    name = e[0:32].split(b"\x00")[0].decode("latin1")
    fname = e[32:92].split(b"\x00")[0].decode("latin1")
    pos, data_off, data_size = struct.unpack_from("<3I", e, 0x60)
    print(f"{name:<20}{fname:<28}{data_off:>14}{data_size:>14}")
