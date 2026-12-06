import os, sys

def split_deb(path, outdir):
    d = open(path, 'rb').read()
    assert d[:8] == b'!<arch>\n', d[:8]
    off = 8
    os.makedirs(outdir, exist_ok=True)
    parts = []
    while off + 60 <= len(d):
        hdr = d[off:off+60]
        name = hdr[:16].decode('ascii', 'replace').strip().rstrip('/')
        size = int(hdr[48:58].decode('ascii').strip())
        data = d[off+60:off+60+size]
        print(f'{name} {size}')
        if name.startswith('data.tar') or name.startswith('control.tar'):
            fn = os.path.join(outdir, name)
            open(fn, 'wb').write(data)
            parts.append(fn)
        off += 60 + size + (size % 2)
    return parts

for p in sys.argv[1:]:
    print('==', p)
    split_deb(p, os.path.splitext(p)[0] + '_parts')
