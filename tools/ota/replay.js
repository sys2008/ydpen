// 把抓到的 OTA 请求重放到真实服务器，拿到固件地址和分片信息
// 注意：本机 hosts 已把域名劫持到 192.168.137.1，所以这里必须用公共 DNS 解析真实 IP
const fs = require('fs');
const path = require('path');
const http = require('http');
const https = require('https');
const dns = require('dns');

const LOG = path.join(__dirname, 'requests.log');
const OUT = path.join(__dirname, 'response.json');

function lastRequest() {
  const lines = fs.readFileSync(LOG, 'utf8').split(/\r?\n/).filter(l => l.trim().startsWith('{'));
  if (!lines.length) throw new Error('requests.log 里没有抓到 HTTP 请求');
  return JSON.parse(lines[lines.length - 1]);
}

const rec = lastRequest();
const hostHeader = rec.headers.host;
const host = hostHeader.split(':')[0];
const port = hostHeader.includes(':') ? parseInt(hostHeader.split(':')[1], 10) : 80;

// 允许用参数覆盖 version，例如: node replay.js 99.99.90
const verArg = process.argv[2];
let bodyObj = null;
if (verArg) {
  try {
    bodyObj = JSON.parse(rec.body);
    bodyObj.version = verArg;
    console.log('版本覆盖为:', verArg);
  } catch (e) { console.error('body 不是 JSON，无法覆盖 version'); }
}

console.log('重放:', rec.method, `http://${host}${rec.url}`);
console.log('body:', rec.body);

const resolver = new dns.Resolver();
resolver.setServers(['223.5.5.5', '119.29.29.29']);
resolver.resolve4(host, (err, addrs) => {
  if (err || !addrs || !addrs.length) {
    console.error('真实 IP 解析失败:', err && err.message);
    process.exit(1);
  }
  const ip = addrs[0];
  console.log('真实 IP:', ip);

  const body = Buffer.from(bodyObj ? JSON.stringify(bodyObj) : (rec.body || ''), 'utf8');
  const headers = { ...rec.headers };
  delete headers['proxy-connection'];
  headers['content-length'] = body.length;

  const req = http.request({
    host: ip,
    port: 80,
    method: rec.method,
    path: rec.url,
    headers
  }, res => {
    let data = '';
    res.setEncoding('utf8');
    res.on('data', c => data += c);
    res.on('end', () => {
      console.log('HTTP', res.statusCode);
      console.log(data);
      try {
        const json = JSON.parse(data);
        fs.writeFileSync(OUT, JSON.stringify(json, null, 2), 'utf8');
        console.log('\n已保存 ->', OUT);
        const v = json.data && json.data.version;
        if (v) {
          console.log('\n=== 关键信息 ===');
          console.log('deltaUrl  :', v.deltaUrl);
          console.log('bakUrl    :', v.bakUrl);
          console.log('fileSize  :', v.fileSize);
          console.log('md5sum    :', v.md5sum);
          console.log('sha       :', v.sha);
          console.log('分片数    :', (v.segmentMd5 || []).length);
          console.log('endpos    :', JSON.stringify((v.segmentMd5 || []).map(s => s.endpos)));
        }
      } catch (e) {
        console.error('响应不是 JSON');
      }
    });
  });
  req.on('error', e => console.error('请求失败:', e.message));
  req.end(body);
});
