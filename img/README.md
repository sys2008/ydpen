# 固件镜像目录（本地专用）

| 文件 | 大小 | 说明 |
|---|---:|---|
| `NOezAn9H.img` | 约 2.28 GB | 从 OTA 响应中下载到的原始固件包 |
| `patched.img` | 约 2.28 GB | 在原包偏移 `0x85CE195F` 等长替换密码哈希后的补丁包 |

这两个文件**不在 GitHub 发布快照中**：单文件超过 GitHub 100 MB 限制，
且属于厂商固件，不适合公开分发。分析脚本见 [`../tools/firmware/`](../tools/firmware/README.md)，
补丁链路见 [`../tools/ota/`](../tools/ota/README.md)。

请只在自己拥有、且符合当地法律与厂商条款的设备上进行实验。
