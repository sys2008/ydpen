import mmap, sys, re, os

p = sys.argv[1] if len(sys.argv) > 1 else r"C:\Users\33972\ydpen\img\NOezAn9H.img"
size = os.path.getsize(p)
print(f"file: {p}")
print(f"size: {size} bytes ({size/1024/1024:.1f} MB)")

with open(p, "rb") as f:
    head = f.read(64)
    print("magic:", head[:16])
    if head[:4] == b"RKFW":
        print("=> Rockchip RKFW firmware container")
    elif head[:4] == b"RKAF":
        print("=> RKAF (update image)")
    else:
        print("=> unknown container")

    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

    needles = [b"adbd_auth.sh", b"adb_auth.sh", b".adb_auth_verified",
               b"password incorrect", b"md5sum", b"sha256sum"]
    for n in needles:
        idxs = []
        start = 0
        while True:
            i = mm.find(n, start)
            if i < 0:
                break
            idxs.append(i)
            start = i + 1
            if len(idxs) > 40:
                break
        print(f"\n[{n.decode()}] hits={len(idxs)}")
        for i in idxs[:10]:
            print(f"  @0x{i:x} ({i})")

    # 找到 password incorrect 附近打印脚本上下文
    i = mm.find(b"password incorrect")
    if i > 0:
        lo = max(0, i - 1200)
        hi = min(size, i + 400)
        print("\n===== context around 'password incorrect' =====")
        chunk = mm[lo:hi]
        try:
            print(chunk.decode("utf-8", "replace"))
        except Exception:
            print(chunk)
    else:
        # 尝试用 adbd_auth 定位
        j = mm.find(b"adbd_auth")
        if j > 0:
            lo = max(0, j - 800); hi = min(size, j + 1200)
            print("\n===== context around 'adbd_auth' =====")
            print(mm[lo:hi].decode("utf-8", "replace"))

    mm.close()
