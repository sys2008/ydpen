# OTA 抓包与固件补丁工具链

把设备的 OTA 升级流程拆成四步，每一步都是独立脚本，便于单独验证。

## 流程

```
设备 ──(hosts 劫持到 PC)──► capture-server.js  ──► requests.log
                                  │
                                  └─► replay.js（用公共 DNS 重放真实请求）─► response.json
                                                                              │
                                                                              ▼
                                                                     patch.py（改密码哈希 + 重算校验）
                                                                              │
                                                                              ▼
                                                                     fake-response.json
                                                                              │
                                                                              ▼
                                                                     fake-ota.js（喂给设备）
```

| 文件 | 作用 |
|---|---|
| `capture-server.js` | 80 端口记录 OTA 请求（含 443 TLS 探测），并按需提供 `img/` 下的镜像文件 |
| `replay.js` | 取 `requests.log` 最后一条请求，绕过本机 hosts 用公共 DNS 解析真实 IP 重放；可用参数覆盖版本号 |
| `patch.py` | 复制镜像，在 `0x85CE195F` 等长替换密码 MD5，重算整包 MD5/SHA256 与分片 MD5 |
| `verify.py` | 用原始镜像校验 `response.json` 中的整包与分片摘要，确认解析逻辑正确 |
| `fake-ota.js` | 80 端口返回伪造的更新响应，14514 端口提供带 `Range` 支持的 `patched.img` |

## 运行前提

- 固件镜像放在仓库根目录 `img/`（脚本里已改为从 `__dirname` 上两级定位，不再要求与本目录同层）。
- `requests.log`、`response.json`、`fake-response.json` 是运行产物/抓包数据，**没有发布到 GitHub**，
  需要在本机重新抓包生成。
- 需要监听 80/443 端口（捕获阶段）和 14514 端口（文件服务阶段），并修改设备侧 hosts 指向 PC。
- Windows 上 `curl` 下载附件要加 `--ssl-no-revoke`；Git 操作要加 `-c http.schannelCheckRevoke=false`。

## 安全与边界

这套工具只用于自己拥有的设备与固件。补丁是等长替换（32 字节 MD5 换 32 字节 MD5），
不会改变镜像长度或分片边界；重算校验是为了让设备能接受被修改的包。
请勿用于绕过他人设备的认证或分发修改过的固件。
