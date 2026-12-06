import mmap, sys, re

P = r'C:\Users\33972\ydpen\img\NOezAn9H.img'

terms = {
    'webview': [b'webview', b'WebView'],
    'webview_lib': [b'libwebviewchromium', b'com.android.webview', b'monochrome', b'trichrome'],
    'browser_pkg': [b'ViaBrowser', b'org.mozilla', b'geckoview', b'com.android.chrome', b'com.android.browser'],
    'build': [b'ro.build.version.release', b'ro.build.version.sdk', b'ro.product.cpu.abi', b'ro.product.model'],
    'touch': [b'goodix', b'Goodix', b'gt9xx', b'GT9', b'ft5x06', b'focaltech', b'hynitron', b'cst3', b'ili210', b'edt_ft5', b'silead', b'msg2133'],
    'input': [b'multitouch', b'ABS_MT_POSITION_X', b'input_dev'],
}

with open(P, 'rb') as f:
    mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    for group, ts in terms.items():
        print(f'=== {group} ===')
        for t in ts:
            cnt = 0
            first = []
            pos = 0
            while True:
                i = mm.find(t, pos)
                if i < 0:
                    break
                cnt += 1
                if len(first) < 3:
                    s = max(0, i - 40)
                    ctx = mm[s:i + len(t) + 40]
                    ctx = re.sub(rb'[^\x20-\x7e]', b'.', ctx).decode('ascii', 'replace')
                    first.append((hex(i), ctx))
                pos = i + 1
                if cnt > 20000:
                    break
            print(f'{t.decode("ascii","replace"):28s} {cnt:6d}', end='')
            for off, ctx in first:
                print(f'\n    {off}: {ctx}', end='')
            print()
    mm.close()
