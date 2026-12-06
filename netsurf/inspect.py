import struct, tarfile, os, sys

p = r'netsurf-fb_parts\data\usr\bin\netsurf-fb'
d = open(p,'rb').read()

# --- ELF64 dynamic section parse ---
assert d[:4] == b'\x7fELF'
is64 = d[4] == 2
e_shoff = struct.unpack_from('<Q', d, 0x28)[0]
e_shentsize = struct.unpack_from('<H', d, 0x3A)[0]
e_shnum = struct.unpack_from('<H', d, 0x3C)[0]
e_shstrndx = struct.unpack_from('<H', d, 0x3E)[0]

secs = []
for i in range(e_shnum):
    off = e_shoff + i*e_shentsize
    name, typ, flags, addr, offset, size, link, info, align, entsize = struct.unpack_from('<IIQQQQIIQQ', d, off)
    secs.append(dict(name=name, typ=typ, offset=offset, size=size, link=link, entsize=entsize))

shstr = secs[e_shstrndx]
def sname(n):
    end = d.index(b'\0', shstr['offset']+n)
    return d[shstr['offset']+n:end].decode()

needed = []
runpath = None
for s in secs:
    if s['typ'] == 6:  # SHT_DYNAMIC
        strtab = secs[s['link']]
        for o in range(s['offset'], s['offset']+s['size'], 16):
            tag, val = struct.unpack_from('<qQ', d, o)
            if tag == 0: break
            if tag == 1:
                end = d.index(b'\0', strtab['offset']+val)
                needed.append(d[strtab['offset']+val:end].decode())
            if tag == 29:
                end = d.index(b'\0', strtab['offset']+val)
                runpath = d[strtab['offset']+val:end].decode()

print('NEEDED:')
for n in needed:
    print('  ', n)
print('RUNPATH:', runpath)

# look for surface name candidates
for name in [b'linux', b'sdl', b'vnc', b'wld', b'x', b'able', b'ram']:
    print(name, d.count(name))

# --- extract libnsfb + framebuffer frontend ---
out = 'src'
os.makedirs(out, exist_ok=True)
want = ('netsurf-all-3.10/libnsfb/', 'netsurf-all-3.10/netsurf/frontends/framebuffer/',
        'netsurf-all-3.10/netsurf/include/', 'netsurf-all-3.10/netsurf/utils/')
with tarfile.open('netsurf_3.10.orig.tar.gz','r:gz') as t:
    members = [m for m in t.getmembers() if m.name.startswith(want) and m.isfile()]
    for m in members:
        try:
            t.extract(m, out, filter='data')
        except Exception as e:
            print('skip', m.name, e)
print('extracted', len(members), 'files')
