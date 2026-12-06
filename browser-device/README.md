# 浏览器设备适配（file chooser / 拍照 / 键盘桥）

基于 [wanfeng74/youdao-browser-pen](https://github.com/wanfeng74/youdao-browser-pen) 的
WPE WebKit + DRM 浏览器，在真机上补上文件上传、拍照和输入桥。发布快照只包含源码与脚本，
`*.so`、数据库、截图、`dis.txt` 反汇编文本均不发布。

## 主要文件

| 文件 | 作用 |
|---|---|
| `src/pen_file_chooser_chroot.c` | 已验证可用的 shim 版本：DOM 浮层、图库/多选、相机预览、键盘穿透 |
| `src/pen_file_chooser_portal.c` | 在同一基线上加入 captive portal 跳转与 24 h 时间戳（仍需真机复验） |
| `src/pen_file_chooser_bak8.c`、`src/pen_file_chooser_device_current.c` | 备份/设备当前版本；bak8 中文完好但函数体被截断，不能直接编译 |
| `src/pen_preview.c`、`src/pen_photo.c` | V4L2 预览与拍照，使用 stb_image / stb_image_write |
| `src/index.js`、`src/run.sh` | 页面入口与 WPE 启动/崩溃重启逻辑 |
| `src/build.sh` | 在 chroot 内 `gcc -shared -fPIC` 编译 shim 并部署到包目录 |
| `src/chooser_check*.js`、`src/*.diff` | 无 UI 探针与版本差异对照 |

## 工作方式

- shim hook `webkit_web_view` 的 file chooser 符号，注入 HTML/CSS 浮层；
  内置 `127.0.0.1:18765` HTTP 服务提供缩略图、原图和预览图，绕开 CSP 与 `file://` 限制。
- 通过 `/userdisk/pen-upload.probe` 文件下发动作（`geom`、`click:<selector>`、
  `multitest`、`singletest`、`files`），用注入 JS 读回几何与状态，实现无 UI 自动化测试。
- 键盘桥：`read` hook 在 `keyboard/requests/` 非空时，把 WPE 对 `/dev/input/event*`
  的读取替换为无害 SYN 事件，使触摸不干扰键盘应用。

## 真机状态与坑

- 竖屏 280×936，预览图按逆时针 90° 映射；NV12 的 UV 必须按 `x & ~1` 取样，
  否则预览变黑白。
- CSS 按钮要 `box-sizing:border-box`，图库条目多时按钮要放在独立滚动容器外。
- 启动前清理残留的 `pen_preview` 进程，否则 `/dev/video30` 被占用。
- 已知限制：设备上没有可用的全局键盘后端，"点键盘按键 → 网页响应" 无法闭环验证。

详细调试记录见 [`../docs/DEV_EXPERIENCE.md`](../docs/DEV_EXPERIENCE.md) 第 5 节。
