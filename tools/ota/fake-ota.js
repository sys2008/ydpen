// 假 OTA 服务器：返回伪造的更新信息 + 提供改过的固件下载
const http = require('http');
const fs = require('fs');
const path = require('path');

const TEMPLATE = path.join(__dirname, 'fake-response.json');
// 固件镜像体积很大，集中放在仓库根目录的 img/，不随脚本一起搬动
const IMG = path.resolve(__dirname, '..', '..', 'img', 'patched.img');
const PORT_OTA = 80;
const PORT_FILE = 14514;

function loadTemplate() {
  return fs.readFileSync(TEMPLATE, 'utf8');
}

// ---- OTA 接口 ----
const ota = http.createServer((req, res) => {
  const chunks = [];
  req.on('data', c => chunks.push(c));
  req.on('end', () => {
    const body = Buffer.concat(chunks).toString('utf8');
    console.log(`[OTA] ${req.method} ${req.url}`);
    console.log(`[OTA] body: ${body}`);

    let tpl;
    try { tpl = loadTemplate(); } catch (e) {
      res.writeHead(500); res.end('template missing'); return;
    }
    // 回显请求里的 timestamp/sign 无关，直接返回伪造结果
    res.writeHead(200, { 'Content-Type': 'application/json;charset=UTF-8' });
    res.end(tpl);
    console.log('[OTA] served fake update response');
  });
});

// ---- 固件文件 ----
const files = http.createServer((req, res) => {
  const name = path.basename(decodeURIComponent(req.url.split('?')[0]));
  console.log(`[FILE] ${req.method} ${req.url} range=${req.headers.range || '-'}`);

  if (!fs.existsSync(IMG)) { res.writeHead(404); res.end('no img'); return; }
  const stat = fs.statSync(IMG);
  const range = req.headers.range;

  if (range) {
    const m = /bytes=(\d+)-(\d*)/.exec(range);
    if (!m) { res.writeHead(416); res.end(); return; }
    const start = parseInt(m[1], 10);
    const end = m[2] ? Math.min(parseInt(m[2], 10), stat.size - 1) : stat.size - 1;
    if (start >= stat.size) { res.writeHead(416, { 'Content-Range': `bytes */${stat.size}` }); res.end(); return; }
    res.writeHead(206, {
      'Content-Type': 'application/octet-stream',
      'Content-Range': `bytes ${start}-${end}/${stat.size}`,
      'Accept-Ranges': 'bytes',
      'Content-Length': end - start + 1
    });
    fs.createReadStream(IMG, { start, end }).pipe(res);
  } else {
    res.writeHead(200, {
      'Content-Type': 'application/octet-stream',
      'Content-Length': stat.size,
      'Accept-Ranges': 'bytes'
    });
    fs.createReadStream(IMG).pipe(res);
  }
});

ota.listen(PORT_OTA, '0.0.0.0', () => console.log(`[OTA] listening :${PORT_OTA}`));
files.listen(PORT_FILE, '0.0.0.0', () => console.log(`[FILE] listening :${PORT_FILE}`));
