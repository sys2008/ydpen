# 第三方 miniapp 安装包（`.amr`）

本目录保留本机下载、安装验证过的第三方 miniapp 包。**安装包体积从几十 KB 到 200 MB 不等，
没有发布到 GitHub**，请从各项目的上游 Releases 自行获取。

| 包 | appid | 上游项目 |
|---|---|---|
| PenTerm 9.4.0 | `8001999000000001` | [gwjcfls/pen-term](https://github.com/gwjcfls/pen-term) |
| Doge 计算器 1.2.0 | `8001145141919810` | [adogecheems/doge-calculator](https://github.com/adogecheems/doge-calculator) |
| Doge 阅读 1.1.2 | `8001145141919811` | [adogecheems/doge-reader](https://github.com/adogecheems/doge-reader) |
| Doge 漫画 1.3.1 | `8001145141919812` | [adogecheems/doge-comic](https://github.com/adogecheems/doge-comic) |
| LocalSend X 版 2.7.17 | `8010001822789981` | [mcBill1/youdao-localsend](https://github.com/mcBill1/youdao-localsend) |
| WPE 浏览器 1.5.8 | `8002482420830506` | [wanfeng74/youdao-browser-pen](https://github.com/wanfeng74/youdao-browser-pen) |

注意 LocalSend 的 X / Space 机型包不同，X 机型 appid 尾号 981，Space 尾号 980。

## 安装流程

```sh
adb -s <序列号> push xxx.amr /userdisk/
adb -s <序列号> shell "miniapp_cli uninstall <appid>"   # 覆盖安装不会重解原生库
adb -s <序列号> shell "miniapp_cli install /userdisk/xxx.amr"
adb -s <序列号> shell "miniapp_cli start <appid>"        # 不要加 --index
```

浏览器包约 209 MB，`/data/local/tmp` 只有 74 MB 放不下，必须 push 到 `/userdisk`。

## 下载脚本

`download_browser.py` 是断点续传下载器：把 4 MB 分片并发拉取到 `.partNNNN` 文件，
全部成功后按顺序合并。脚本里的 URL、输出路径和大小是按当时环境写死的，
换包时要改 `URL` / `OUT` / `TOTAL` / `CHUNK`。Windows 上 SSL 校验失败时可加
`--ssl-no-revoke` 对应的 curl 参数，或像脚本里那样关闭证书校验（仅限可信上游）。
