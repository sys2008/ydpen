import os, ssl, time, urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed

ssl._create_unverified_context()
URL = "https://github.com/wanfeng74/youdao-browser-pen/releases/download/v1.5.8/8002482420830506.1_5_8.amr"
OUT = r"C:\Users\33972\ydpen\amr\youdao-browser-1.5.8.amr"
TOTAL = 208968808
CHUNK = 4 * 1024 * 1024
WORKERS = 4

start = os.path.getsize(OUT) if os.path.exists(OUT) else 0
print(f"existing={start} total={TOTAL} remaining={TOTAL-start}", flush=True)
ranges = [(s, min(s + CHUNK, TOTAL) - 1) for s in range(start, TOTAL, CHUNK)]
print(f"chunks={len(ranges)} workers={WORKERS}", flush=True)

def fetch(idx, s, e):
    part = f"{OUT}.part{idx:04d}"
    want = e - s + 1
    if os.path.exists(part) and os.path.getsize(part) == want:
        return idx, want, True
    for attempt in range(10):
        try:
            req = urllib.request.Request(URL, headers={
                "Range": f"bytes={s}-{e}",
                "User-Agent": "Mozilla/5.0",
                "Accept-Encoding": "identity",
            })
            with urllib.request.urlopen(req, timeout=90) as resp, open(part, "wb") as f:
                while True:
                    buf = resp.read(65536)
                    if not buf:
                        break
                    f.write(buf)
            if os.path.getsize(part) == want:
                return idx, want, True
        except Exception as ex:
            print(f"chunk {idx} attempt {attempt+1}: {ex}", flush=True)
            time.sleep(3 + attempt)
    return idx, os.path.getsize(part) if os.path.exists(part) else 0, False

done = 0
failed = []
with ThreadPoolExecutor(max_workers=WORKERS) as ex:
    futures = [ex.submit(fetch, i, s, e) for i, (s, e) in enumerate(ranges)]
    for fut in as_completed(futures):
        idx, got, ok = fut.result()
        done += got
        if not ok:
            failed.append(idx)
        if (len(failed) + sum(1 for _ in [])) == 0:
            pass
        print(f"progress {done}/{TOTAL-start} failed={len(failed)}", flush=True)

if failed:
    print(f"FAILED chunks: {failed}", flush=True)
    raise SystemExit(1)

with open(OUT, "ab") as f:
    for i in range(len(ranges)):
        part = f"{OUT}.part{i:04d}"
        with open(part, "rb") as pf:
            while True:
                buf = pf.read(1024 * 1024)
                if not buf:
                    break
                f.write(buf)
        os.remove(part)

size = os.path.getsize(OUT)
print(f"FINAL size={size} expected={TOTAL} match={size == TOTAL}", flush=True)
