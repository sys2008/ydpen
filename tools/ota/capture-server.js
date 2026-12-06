// 假 OTA 服务器 / 抓包器
// 第一阶段：只记录词典笔发来的请求，返回占位响应
const http = require('http');
const fs = require('fs');
const path = require('path');

const LOG = path.join(__dirname, 'requests.log');
// 固件镜像体积很大，集中放在仓库根目录的 img/，不随脚本一起搬动
const IMG_DIR = path.resolve(__dirname, '..', '..', 'img');

const server = http.createServer((req, res) => {
  const chunks = [];
  req.on('data', c => chunks.push(c));
  req.on('end', () => {
    const body = Buffer.concat(chunks).toString('utf8');

    // 如果是下载固件的请求，走文件服务
    if (req.url.toLowerCase().includes('.img')) {
      const name = path.basename(decodeURIComponent(req.url.split('?')[0]));
      const file = path.join(IMG_DIR, name);
      console.log('[IMG] request:', req.url, '->', file);
      if (fs.existsSync(file)) {
        const stat = fs.statSync(file);
        const range = req.headers.range;
        if (range) {
          const m = /bytes=(\d+)-(\d*)/.exec(range);
          const start = parseInt(m[1], 10);
          const end = m[2] ? parseInt(m[2], 10) : stat.size - 1;
          res.writeHead(206, {
            'Content-Type': 'application/octet-stream',
            'Content-Range': `bytes ${start}-${end}/${stat.size}`,
            'Accept-Ranges': 'bytes',
            'Content-Length': end - start + 1
          });
          fs.createReadStream(file, { start, end }).pipe(res);
        } else {
          res.writeHead(200, {
            'Content-Type': 'application/octet-stream',
            'Content-Length': stat.size,
            'Accept-Ranges': 'bytes'
          });
          fs.createReadStream(file).pipe(res);
        }
        return;
      }
      res.writeHead(404); res.end('no img');
      return;
    }

    const rec = {
      time: new Date().toISOString(),
      method: req.method,
      url: req.url,
      headers: req.headers,
      body
    };
    fs.appendFileSync(LOG, JSON.stringify(rec) + '\n');
    console.log('>>> CAPTURED', req.method, req.url);
    console.log(body);

    res.writeHead(200, { 'Content-Type': 'application/json;charset=UTF-8' });
    res.end(JSON.stringify({ status: 1000, msg: 'captured', data: {} }));
  });
});

server.listen(80, '0.0.0.0', () => console.log('[capture-server] listening on 0.0.0.0:80'));

// 443 探测：判断词典笔是否已经改用 HTTPS
const net = require('net');
const tlsProbe = net.createServer(sock => {
  sock.once('data', buf => {
    const isTls = buf.length > 5 && buf[0] === 0x16 && buf[1] === 0x03;
    let sni = '';
    if (isTls) {
      const s = buf.toString('latin1');
      const m = /([a-z0-9-]+\.)+[a-z]{2,}/gi.exec(s);
      if (m) sni = m[0];
    }
    const line = `[443] ${isTls ? 'TLS' : 'PLAIN'} from ${sock.remoteAddress} sni=${sni}\n`;
    fs.appendFileSync(path.join(__dirname, 'requests.log'), line);
    console.log(line.trim());
    sock.destroy();
  });
  sock.on('error', () => {});
});
tlsProbe.on('error', e => console.log('[capture-server] 443 probe unavailable:', e.code));
tlsProbe.listen(443, '0.0.0.0', () => console.log('[capture-server] 443 probe listening'));

