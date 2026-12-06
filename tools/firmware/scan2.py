import mmap, math, collections

P = r'C:\Users\33972\ydpen\img\NOezAn9H.img'

def find_all(mm, pat, limit=8):
    out = []
    pos = 0
    while len(out) < limit:
        i = mm.find(pat, pos)
        if i < 0:
            break
        out.append(i)
        pos = i + 1
    return out

with open(P, 'rb') as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    size = len(mm)
    print('size', size, hex(size))
    for name, pat in [('ANDROID!', b'ANDROID!'), ('RKNS', b'RKNS'), ('LDR ', b'LDR '),
                      ('gzip', b'\x1f\x8b\x08'), ('lz4', b'\x04\x22\x4d\x18'),
                      ('zstd', b'\x28\xb5\x2f\xfd'), ('sparse', b'\x3a\xff\x26\xed'),
                      ('erofs', b'\xe2\xe1\xf5\xe0')]:
        offs = find_all(mm, pat, 8)
        print(f'{name:10s}', [hex(o) for o in offs])

    # ext4 superblock magic at 4K-aligned partition + 0x438
    ext4 = []
    for base in range(0, size - 0x440, 4096):
        if mm[base + 0x438:base + 0x43a] == b'\x53\xef':
            ext4.append(base)
            if len(ext4) >= 8:
                break
    print('ext4@4k', [hex(o) for o in ext4])

    # erofs superblock magic at partition + 1024
    erofs = []
    for base in range(0, size - 0x404, 4096):
        if mm[base + 0x400:base + 0x404] == b'\xe2\xe1\xf5\xe0':
            erofs.append(base)
            if len(erofs) >= 8:
                break
    print('erofs@4k', [hex(o) for o in erofs])

    for s in [b'ro.build.version', b'build.prop', b'AndroidManifest.xml', b'classes.dex',
              b'libv8', b'quickjs', b'chromium', b'sitronix']:
        offs = find_all(mm, s, 3)
        print(f'{s.decode():22s} count-first3={[hex(o) for o in offs]}')

    for off in [0, 0x4000000, 0x10000000, 0x20000000, 0x30000000, 0x40000000,
                0x50000000, 0x60000000, 0x70000000, 0x7fffffff, 0x85c00000, 0x8e000000]:
        if off + 0x100000 > size:
            continue
        sample = mm[off:off + 0x100000]
        c = collections.Counter(sample)
        ent = -sum((v / len(sample)) * math.log2(v / len(sample)) for v in c.values())
        print(f'entropy @{off:#010x}: {ent:.2f}')
    mm.close()
