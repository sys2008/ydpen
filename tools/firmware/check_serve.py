import urllib.request, hashlib, json

URL = "http://192.168.137.1:14514/patched.img"
LOCAL = r"C:\Users\33972\ydpen\img\patched.img"

req = urllib.request.Request(URL, method="HEAD")
with urllib.request.urlopen(req, timeout=10) as r:
    print("HEAD status:", r.status)
    print("Content-Length:", r.headers.get("Content-Length"))
    print("Accept-Ranges:", r.headers.get("Accept-Ranges"))

req = urllib.request.Request(URL, headers={"Range": "bytes=0-1048575"})
with urllib.request.urlopen(req, timeout=30) as r:
    data = r.read()
print("range status:", r.status, "got:", len(data))

with open(LOCAL, "rb") as f:
    local = f.read(1048576)

print("remote md5:", hashlib.md5(data).hexdigest())
print("local  md5:", hashlib.md5(local).hexdigest())
print("identical :", data == local)

# check the patched bytes are in the served file
OFFSET = 0x85CE195F
req = urllib.request.Request(URL, headers={"Range": f"bytes={OFFSET}-{OFFSET+34}"})
with urllib.request.urlopen(req, timeout=10) as r:
    chunk = r.read()
print("patched bytes via HTTP:", chunk.decode())

resp = json.load(open(r"C:\Users\33972\ydpen\fake-response.json", encoding="utf-8"))
v = resp["data"]["version"]
print("served version:", v["versionName"], "size:", v["fileSize"], "md5:", v["md5sum"])
