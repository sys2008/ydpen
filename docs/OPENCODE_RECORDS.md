# opencode 记录整理（本机 + 词典笔）

本页是对两份 opencode 会话库的**摘要**，用于说明项目里一些决策是怎么来的。
原始 SQLite 库和完整文本转储仍留在本地 `browser-device/opencode*`，**没有发布**：
其中包含大量提示词、图片、设备路径和可能的凭据，不适合公开。

## 1. 数据来源

| 来源 | 文件 | 内容 |
|---|---|---|
| 本机 opencode | `browser-device/opencode-pc/opencode.db`（约 46 MB） | 6 个会话、1408 条消息；与本项目相关的是 11-21 的 ADB/miniapp 会话和 11-28 的拍照上传会话 |
| 本机文本转储 | `adb.txt`、`upload.txt`、`upload_digest.txt`、`upload_tail.txt` | 上述两个会话的可读摘录 |
| 词典笔 opencode（11-28 备份） | `browser-device/opencode/opencode.db`、`device_opencode.db`（各约 27 MB） | 4 个会话、53 条消息，时间 11-26～11-28 |
| 词典笔 opencode（12-06 最新） | `.chroot-staging/device-latest-opencode.db`（36 MB） | 5 个会话，新增 12-01～12-04 的 chroot/崩溃/旋转会话 |
| 笔上文本转储 | `sessions.txt`（约 190 KB） | 逐条 user/assistant/tool 消息，包含工具输出 |

## 2. 时间线与关键结论

### 11-21：ADB 解锁 → miniapp 安装 → 浏览器选型（本机会话）

用户提问从“搜索 X7 Pro 的 ADB 解锁到 miniapp 安装全部流程”开始，中间经过：
版本 4.9.7、watttoolkit、变砖样例确认；然后转向“能否做一个浏览器运行 DeepSeek 网页端”、、
“opencode 免费端模型能不能用”、“找最轻量化的浏览器，还要有触屏”。

沉淀下来的结论：

- 设备是 Rockchip RK3562 / Y02 板，adb shell 是 root，认证靠 `adbd_auth.sh` 的 MD5 校验。
- `miniapp_cli` 的 `Error connect` 来自残留 socket，不是安装失败。
- 预置 39 个 `.amr`、42 个已注册应用；覆盖安装必须先卸载。
- WPE WebKit + DRM 是当时唯一能在真机上跑起来、且支持触摸的浏览器方案。

### 11-26～11-28：笔上的 opencode 会话

`device_opencode.db` / `opencode.db` 是同一份数据的两份拷贝。会话包括：

- 问候（简单中文问答）；
- **摄像头调用与画面展示**：让 opencode 写出最简单的 `getUserMedia` 页面并创建
  `/root/camera.html`；记录里明确提到 `getUserMedia` 需要 HTTPS 或 localhost 安全上下文，
  `file://` 直接打开会失败；
- 后续会话围绕 shim、截图和 WPE 行为验证。

### 11-28：拍照上传实现（本机会话）

用户要求“实现真正选择拍照或点击上传照片（旧逻辑）”，直接用默认 DeepSeek 页面测试，
并强调“黑屏问题也是要解决的一大问题”。记录中的过程：

1. 确认设备是 aarch64 嵌入式 Linux、`/userdisk` 可写、WPE WebKit + DRM 直出、有 V4L2 摄像头节点；
2. 现有 shim 只是“自动选最新照片”，需要改成真选择；
3. `pen_photo` 单独调用正常（约 1.1 秒、240 KB）；
4. 程序化点击 `input[type=file]` 会触发 `run-file-chooser`，浮层能显示；
5. `miniapp_cli capture` 抓 DRM 层只有白图，改用注入探针读回几何；
6. 设备一度从 adb 断开（相机/DRM 操作触发），重启后需要重新认证。

这些记录直接对应 `browser-device/` 里的最终实现和
[`BROWSER_PORTAL_DEEPSEEK.md`](BROWSER_PORTAL_DEEPSEEK.md) 中的行为约定。

### 12-01～12-04：chroot bind mount、崩溃根因与旋转需求（设备最新会话）

12-06 复查时笔上 `opencode.db` 已增加到 5 个会话（36 MB），新增
`ses_dcffde2dcffeKDWAvJs2JTBwzy`，标题「apt.sh 挂载根目录到 chroot」，时间跨度 12-01～12-04。
它的用户消息和助手结论直接解释了设备上几个“已知未解决”项：

| 时间 | 用户/结论 |
|---|---|
| 12-01 | 修改 `apt.sh`，把宿主根目录 bind mount 到 chroot 的 `/root/ydpen`（所以 chroot 里该目录会看到 2 GB+ 的 `/oem`，发布快照必须排除） |
| 12-02 | 修复“PenTerm 退出就重启”；助手定位到 WPE 启动器覆盖 GPU 模式 → mali probe 失败 → `rmmod` 留下悬空 notifier → suspend/相机停止时 panic，改 `gpu-runtime.sh` 读取顺序后解决 |
| 12-03 | 关机问题已修复；退出重启仍在查，助手用 gdb/strace/core 抓取，发现 abort 在 `JS_FreeContext`/`JS_RunGC` 的 `free()` 里，怀疑堆破坏 |
| 12-04 08:36 | **根因确认**：`pen-term/src/quickjs.h` 的 `JSRefCountHeader` 布局错误（引用计数头算到对象前 4 字节，系统 QuickJS 在偏移 0），每次 `JS_DupValue`/`JS_FreeValue` 都破坏前一个堆块；修正后 ASAN 干净 |
| 12-04 10:30–10:57 | 连续 3 轮 Home 退出验证：miniapp 始终同一 PID、无新 core、相机/浏览器插件正常；随后按用户要求清除 5 个旧 core（726 MB → 4 KB） |
| 12-04 11:03 | 用户提出“旋转按钮 90° + 滑动滚动 opencode”；助手确认页面 JS 只有 `.js.bin` 字节码，开始准备反编译/重编译，会话在此结束 |

这解释了为什么 9.4.7 要以设备 `penterm-src-fixed`（Dec 4）为基础：C 插件已经包含
QuickJS 修复和越界保护，页面 JS 则在 9.4.6 的源码上补旋转与滑动逻辑。

## 3. 后续记录去哪了

11-28 之后的调试（PenTerm 鼠标协议、缺字方框、退出重启、portal 移植、
lite mode、9.4.6 发布）主要在 WorkBuddy 会话与设备日志里，而不是 opencode 库。
对应的整理结果见：

- [`DEV_EXPERIENCE.md`](DEV_EXPERIENCE.md)
- [`PENTERM_OPENCODE_CLICK.md`](PENTERM_OPENCODE_CLICK.md)
- [`BROWSER_PORTAL_DEEPSEEK.md`](BROWSER_PORTAL_DEEPSEEK.md)
- [`device-fixes/README.md`](../device-fixes/README.md)

## 4. 隐私处理

发布时只对会话库做了**人工阅读与摘要**，没有上传 `.db` 文件或图片数据；
设备侧的 `history.db`、`Favorite/PenTerm/*.json`、`corefile/` 等也未取回。
如需复现某条结论，请在本机原始记录中按会话 ID 查找。
