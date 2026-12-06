import mmap, re

p = r"C:\Users\33972\ydpen\img\NOezAn9H.img"

with open(p, "rb") as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

for label, start, end in [
    ("md5/checksum region", 0x508600, 0x508d00),
    ("segment region",      0x506900, 0x506d00),
]:
    print(f"\n===== {label}  0x{start:x}-0x{end:x} =====")
    chunk = mm[start:end]
    for s in re.findall(rb"[\x20-\x7e]{4,}", chunk):
        print(" ", s.decode("utf-8", "replace"))

# find any signature verification keywords in the whole image
print("\n===== global keyword scan =====")
for n in [b"verify_file_md5", b"segment_arr_info_parse", b"segment_info_get",
          b"Checksum failed", b"signature verify", b"verify_signature",
          b"public key", b"PUBKEY", b"x509", b"pkcs7", b"openssl"]:
    c = mm.find(n)
    print(f"  {n.decode():<24} -> {hex(c) if c > 0 else 'not found'}")

mm.close()
