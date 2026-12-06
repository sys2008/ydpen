# 浏览器：认证 Wi-Fi 登录与网页版 DeepSeek

浏览器本体是 [wanfeng74/youdao-browser-pen](https://github.com/wanfeng74/youdao-browser-pen) v1.5.8
（appid `8002482420830506`，WPE WebKit + DRM 直出，280×936 竖屏）。
本仓库的 `browser-device/` 是在它之上做的真机适配，最终产物已取回到
[`../device-fixes/`](../device-fixes/README.md)。

## 1. 默认打开网页版 DeepSeek

`browser-device/src/index.js` 第 4 行：

```js
const DEFAULT_BROWSER_URL = 'https://chat.deepseek.com/';
```

`run.sh` 里的 `WPE_DEFAULT_URL` 仍是 `https://m.baidu.com/`，但通过 miniapp 入口启动时
`index.js` 会把默认页指向 DeepSeek。真机日志确认标题依次变为
`DeepSeek` → `DeepSeek - 探索未至之境`，并曾打开“第10题解答 - DeepSeek”。

因为 DRM 直出层无法被 `miniapp_cli capture` 抓到（截图是 2738 字节白图），
验证页面状态主要靠：

- `pen-upload.log` 里的 `title:` 记录；
- 注入 JS 探针读取 DOM 几何/标题；
- `/userdisk/term/` 下的真机截图（本次未取回，避免个人照片外泄）。

## 2. 需要网页认证的 Wi-Fi（captive portal）

学校/酒店 Wi-Fi 常要求先在浏览器里点“同意/登录”。shim 里的处理链路：

1. `on_load_failed()` 捕获页面加载失败，把失败的 URL 存为 `portal_return_url`，
   然后 `start_portal_probe()`（探测间隔至少 25 秒）。
2. 探测线程以清理过的环境执行 `/userdisk/pen-netcheck.sh`；若输出是 `http://` /
   `https://` 的认证页且不同于上次，写入 `portal_ready`，日志出现
   `captive portal detected: ...`。
3. 主循环的 5 秒 tick 调用 `portal_pump()`，用 `location.replace()` 跳到认证页，
   并记录 `portal_active_until`。
4. 用户完成认证后，连续两次探测恢复正常 → 置 `portal_back_flag`，
   `portal_pump()` 自动跳回原来的 DeepSeek 页面。
5. 成功后写 `/userdisk/.pen_portal_done` 时间戳，24 小时内（`PEN_PORTAL_ACTIVE_TTL=86400`）
   再遇到加载失败直接跳过认证探测，避免每次重连都要重新登录。

还可以手工放一个 `/userdisk/.pen_portal.url`（内容是 http/https/file:// URL），
`portal_pump()` 会读一次并打开，随后删除该文件——用于无需 UI 的调试。

**已知状态**：设备上实际存在的是 `/userdisk/.pen_lite_mode1`（多了个 1），
而 shim 检查的是 `/userdisk/.pen_lite_mode`，所以 lite mode 目前**没有生效**。
若性能吃紧，把文件改名为正确路径即可启用：它会注入 CSS 关掉 `backdrop-filter`、
动画和过渡，降低 Skia CPU 合成压力。

## 3. 文件上传 / 拍照（与 DeepSeek 页面的联动）

- shim hook WebKit 的 file chooser，注入 DOM 浮层；内置 `127.0.0.1:18765` HTTP 服务
  提供缩略图、原图和预览图，绕开 CSP 与 `file://` 限制。
- 图库取 `/userdisk/Pictures` 最近 96 张；`chooser.multiple=1` 时显示勾选角标，
  支持一次回传多张（实测 DeepSeek 的 `change` 事件收到 2 个文件）。
- 拍照走“先预览后抓拍”：V4L2 `/dev/video30` 连续抓帧 → `<img>` 每 180ms 刷新 →
  点按钮才调 `pen_photo` 抓 1080×1920 照片。
- **缩略图实时性**（2026-12-06 修复）：旧版把缩略图缓存成 `N.jpg`，只按图库索引命名；
  新拍照后索引整体前移，浏览器虽然带了 `?t=<mtime>` 缓存参数，服务端仍返回旧的 `0.jpg`。
  现在缓存键是 `mtime_路径哈希_索引.jpg`，服务端解析 `?t=` 并参与命名，同时在生成图库快照时
  清理 24 小时前的旧缩略图。真机验证见 [`../device-fixes/README.md`](../device-fixes/README.md)。
- 键盘桥看的是 `.../data/browser/keyboard/requests/` 是否有文件，
  不能用目录非空判断（`backend.json` 常驻）；`read` hook 命中 `/dev/input/event*`
  时替换成无害 SYN 事件，避免键盘应用和 WPE 抢触摸。

设备 `pen-upload.log` 在 12-04 的真实记录包括：

```
shim loaded (choice ui)
message handler registered=1
http server ready on http://127.0.0.1:18765
title: DeepSeek - 探索未至之境
gallery snapshot: 96 photos
chooser multiple=1
chooser shown
js message: cancel
```

## 4. 局限

- 设备当前没有可用的全局键盘后端，程序化聚焦 textarea 只产生 web_input 请求，
  “点软键盘按键 → 网页响应”的闭环无法完成。
- 黑屏问题靠 `run.sh` 有界 5 次崩溃重启 + 冷却期延迟重试兜底；
  设备当前 `run.sh` 比仓库副本少了 `PEN_UPLOAD_PROBE=1`（探针默认关闭）。
- 照片、历史数据库、会话备份含个人信息，未随仓库或 release 分发。
