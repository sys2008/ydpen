# 开发经验：在一支词典笔上做系统级实验

本文是把若干天的真实调试记录整理成的经验清单。目标不是“教程”，而是让下一次实验少走弯路。
涉及的设备为 X7 Pro / Y02 板（RK3562，aarch64，Buildroot 2021.11 / glibc 2.36），
系统为 PenOS 4.x，应用框架为 Falcon miniapp。

## 1. 先把设备环境摸清楚

| 约束 | 实测结果 | 影响 |
|---|---|---|
| 根分区 | erofs，只读 | 系统文件改不动，所有实验落到 `/userdisk`（ext4，约 43 GB 可用） |
| 图形 | `/dev/dri/card0`，无 `/dev/fb0`，原生 280×936 竖屏 | 浏览器/WPE 走 DRM，需处理旋转；UI 按竖屏设计 |
| 输入 | `/dev/input/event4` 等 MT 事件 | 可用 `evinject`/`pen_tap_ev` 注入真实触摸做真机验证 |
| shell | adb root，BusyBox 用户态 | BusyBox `tar` 没有 `-z`，`tar -axf` 会报 invalid tar magic |
| miniapp | Falcon 框架，`.amr` 包，`miniapp_cli` 管理 | 应用生命周期、模块加载都有厂商约定，见本文档第 3 节 |

**先做这几件事再写业务代码**：`cat /proc/device-tree/model`、`hostname`、
`ls /dev/dri`、`adb shell mount`、确认 `/userdisk` 可写。不同机型/固件版本的路径差异很大。

## 2. ADB 与 Windows 工具链

- 设备端 `/usr/bin/adbd_auth.sh` 用密码 MD5 校验。认证成功后生成 `/tmp/.adb_auth_verified`。
- `miniapp_cli` 偶发 `Error connect`：通常是 `/var/run/miniapp-dbg.socket` 残留旧 socket。
  确认无监听后删掉它，kill miniapp 进程让 `guardian_run` 自动重启，等
  `/tmp/MiniappCreateFinishFlag=Finish` 后再试，一般就恢复。
- 同一台电脑可能同时冒出 `emulator-5554`，**所有 adb 命令都显式加 `-s <序列号>`**。
- Git Bash（MSYS）会把 adb 命令里的 `/userdisk/...` 当 Windows 路径改写。
  解决：`MSYS_NO_PATHCONV=1 adb ...`，或把设备路径放在单引号里。
- 从 GitHub 下 Release 附件，Windows schannel 会报吊销检查失败：
  `curl --ssl-no-revoke`；Git 则用 `-c http.schannelCheckRevoke=false`。

## 3. Falcon miniapp 框架的坑

- **包结构**：`.amr` 就是一个带 manifest 的 zip 类容器。原生库按 ABI 放在 `libs/*/`，
  页面 JS 编译成 `.js.bin`。appid 是固定数字串，例如 PenTerm 是 `8001999000000001`。
- **覆盖安装不重解原生库**：升级时必须 `uninstall` → `install`，否则新 `.so` 不生效，
  表现为“改了没效果”。
- **启动参数**：`miniapp_cli start <appid> --index` 是错的，CLI 会把 `--index` 当页面名，
  拼成 `--index.js.bin` 导致失败；正确写法是不带参数。
- **生命周期**：`onLaunch → onShow → onHide → onDestroy`。退出清理只做定时器不够，
  还要注销 `$falcon.on('textEditFinished', ...)` 等总线订阅并 kill PTY 会话，
  否则进程重启；但也要区分“进程崩溃”与“被 AppUpdater 回调重新拉起”——
  后者要看 `YD_PEN_APP.log` 里的 `[APP_UPD]` 记录，不要盲目改 PTY 清理逻辑。
- **入口契约**：自研 entry 时，挂载调用必须写在基类页面里，不是页面子类里；
  页面模块按路径找（`pages/index/*.js.bin`）。
- **JS 字节码**：`.js.bin` 是 `JS_WriteObject(..., JS_WRITE_OBJ_BYTECODE)` 的原始输出，
  和设备上的 QuickJS 版本强相关。必须用设备上的 `libquickjs.so` 编译（`jsfmc`），
  并设置 `LD_LIBRARY_PATH=/oem/YoudaoDictPen/output/libs:/usr/lib:/lib`。
  模块名参数要传完整名（`Component.js`），输出名也必须完全一致；
  写成 `Component.js.js.bin` 时包里新旧文件并存，页面仍加载旧文件。
- **`/tmp` 是 tmpfs**：工具重启即丢，统一放 `/userdisk/skip_re/tools/`。
- **调试总线**：`textEditFinished`、`injectKey` 可以模拟部分输入，但不一定能触发真实
  `onDestroy`（Home 长按才行）。结论要以真机日志为准，不要以模拟输入为准。

## 4. 在比例字体框架里做“真终端”

框架只有比例字体（实测 `i`×61=241px、`M`×61=790px、`0`×61=547px），
用框架文本渲染 `top`/`vim` 一定列错位。解决方案是把渲染下沉到原生插件：

```
PTY 输出 → VT/ANSI 解析 → cols×rows 字符网格 → 8×16 点阵绘制成位图 → zlib 编码 PNG
页面用 <image src="file://…"> 显示，每帧写新文件名，绕开框架图片 URL 缓存
```

经验要点：

- 字体用笔上自带的 `cmtt10.ttf`（Computer Modern Typewriter，真等宽），
  PC 侧用 `tools/mkfont.py` 光栅化成点阵；中文用 `tools/mkcjk.py` 生成 16×16 表。
  重新生成字库时，记得同步 `g_font_special[]` 和 `mkfont.py` 的 `SPECIALS`，
  否则像 `· • … ┃ ┹` 这类字符又会变回空心框。
- reader 线程写环形缓冲，**绝不跨线程回调 JS**，否则框架直接黑屏。
- resize 走 `TIOCSWINSZ`，折叠/展开快捷键条时要同步通知 PTY，否则 `top` 不重排。
- 点终端画面不弹键盘是刻意约定；上下滑用于历史回看。
- 全屏 TUI（opencode 等）启用 SGR 鼠标协议后，要按 `ESC[<b;col;rowM/m` 注入点击/滚轮；
  只在 `term.vtInfo().alt` 为真时启用，普通 shell 保留回看行为。
- 坐标校准：Falcon touch 事件只给 `pageX/pageY`，`pageY` 含 28 px 顶栏，
  必须减去后再除以 16 得到终端行；X 按 8 px/列。
- 性能：CPU governor 已是 `performance` 且 1.416 GHz 是硬件上限，无 GPU，
  合成器是 `skia_raster_shm`。把 Skia 线程 3→4、刷新节流 30→24 fps 比追求新特效更实际。

## 5. 浏览器文件选择、拍照与键盘桥

本地副本在 `browser-device/`，核心是注入到 WPE 进程里的 shim（`pen_file_chooser*.c`）。

- **文件选择**：hook `webkit_web_view` 相关符号，注入 DOM 浮层，提供“图库/文件管理”网格；
  内置 `127.0.0.1:18765` HTTP 服务提供 `/thumb/N.jpg`、`/photo/N`、`/preview.jpg`，
  绕开 CSP 与 `file://` 限制。
- **拍照**：点“拍照”先进入预览（V4L2 `/dev/video30` 连续抓帧），再点按钮才真正抓 1080×1920。
  启动前必须清理残留的 `pen_preview` 进程，否则设备被占用、capture status=0x100。
- **方向/颜色**：原始帧 1920×1080，要按逆时针 90° 映射到 320×568 竖屏；
  NV12 的 UV 取样要用 `uvx = x & ~1` 取正确的 U/V 对，配合 2×2 box filter，
  否则预览会变黑白或严重混叠。
- **CSS**：`width:100%` 不加 `box-sizing:border-box` 会溢出卡片；
  图库条目多时要用独立滚动容器 + 按钮常驻容器外，否则按钮会被推到 y=3851 看不见。
- **键盘桥**：真实目录是 `.../data/browser/keyboard/requests`（不是 `var/keyboard`），
  且 `backend.json` 常驻——不能用“目录非空”判断键盘是否激活，必须看 `requests/` 是否有文件。
  `read` hook 里用 `readlink(/proc/self/fd/N)` 判断是不是 `/dev/input/event*`，
  命中才替换成无害 SYN 事件。
- **黑屏**：多半是 WPE 异常退出（DRM master 被占、SIGTRAP 133）或 10 s 冷却导致不重拉 frame。
  `run.sh` 里做有界 5 次崩溃重启 + 冷却期延迟重试 + 返回 frame 后强制重进兜底。

## 6. OTA 固件补丁链路

完整流程在 `tools/ota/` 与 `tools/firmware/`：

1. `capture-server.js` 监听 80/443，记录设备发来的 OTA 请求到 `requests.log`；
2. `replay.js` 从日志取最后一条请求，用公共 DNS 解析真实 IP 重放，拿到 `response.json`
   （含 `deltaUrl`、`fileSize`、`md5sum`、`sha`、分片 `segmentMd5`）；
3. `patch.py` 复制 2.2 GB 镜像，在偏移 `0x85CE195F` 把旧密码 MD5 换成
   `md5("ydpen2026\n")`，再重算整包 MD5/SHA256 和每个分片的 MD5，
   生成 `fake-response.json`；
4. `fake-ota.js` 在 80 端口返回伪造响应、在 14514 端口提供带 `Range` 支持的 `patched.img`；
5. 设备侧用 hosts 把 OTA 域名劫持到 PC 的 `192.168.137.1`，即可“升级”到改过的包。

要点：

- RKAF 结构头在 `0x59A26` 附近；扫描脚本 `scan*.py` 用来在 2.2 GB 镜像里定位字符串/ext4 超级块。
- 补丁是**等长替换**（MD5 32 字节对 32 字节），不能改变文件长度，否则分片边界全变。
- `verify.py` 先用原镜像验证解析逻辑正确，再去验补丁包——顺序很重要。
- 大文件用 mmap 只读扫描，别整文件读进内存；写补丁时 `fsync` 后再算校验。

## 7. Debian chroot

- 用 debootstrap 1.0.128+nmu2+deb12u2 两阶段构建 bookworm arm64：第一阶段约 31 分钟，
  第二阶段约 10 分钟。
- BusyBox tar 不支持 `-z`，用 `gzip -dc data.tar.gz | tar -xf -` 解包 `.deb`。
- 设备 `/dev/null` 权限是 660（标准是 666），apt-key 会报 permission denied；
  `chmod 666 /dev/null` 后签名验证正常。
- `tools/device/apt-chroot.sh` 放到设备的 `/userdisk/apt.sh`，自动挂载 proc/sys/dev/devpts、
  复制 resolv.conf 后 chroot 执行任意命令。

## 8. 调试方法论

1. **先确认日志在哪**：`YD_PEN_APP.log` 看 miniapp 生命周期与 AppUpdater；
   `wpe-drm.log` 看浏览器/DRM；插件日志注意进程归属——miniapp 插件日志写在宿主 `/tmp`，
   不在 chroot 的 `/tmp`。
2. **用文件探针做无 UI 测试**：例如 `/userdisk/pen-upload.probe` 写 `geom`、
   `click:<selector>`、`multitest` 等动作，注入 JS 读回几何/状态，避免每次手动点屏。
3. **注入真实输入验证**：`/dev/input/event4` 的 MT 协议要同时发 `BTN_TOUCH` 和
   `ABS_MT_TRACKING_ID`，只发 `ABS_MT_POSITION` 会被内核过滤。
4. **保留已知可用版本**：12-01 那次中文字符串整片乱码就是因为覆盖了 `.bak8` 而备份又被截断。
   正确做法是：验证过的版本单独存一份干净副本，改坏时从它恢复，再逐块移植新功能。
5. **编译错误优先于业务逻辑**：先保证 `gcc -c` 0 error、再部署；设备上跑 `readelf -d`
   和 `--dyn-syms` 确认导出符号，别猜。
6. **每次只改一个变量**：一次改坐标 + 协议 + 颜色，出问题无法定位。
7. **真机复验**：所有结论都要回到设备上跑一遍，模拟器/日志推断只作为线索。

## 9. 构建与发布

- PenTerm 用 `tools/build_terminal.py --version X --install` 一键完成：
  交叉编译插件 → 设备上编译页面 JS → 打包 `.amr` → 安装 + 同步保活包。
- `manifest` 版本和 `app.js` 里的 `App.meta.version` 必须一致，否则 AppUpdater 会在
  `onDestroy` 后触发回调把应用重新拉起。
- 同步保活包：把新 `.amr` 也复制到 `/userdisk/skip_re/amr/PenTerm.amr`。
- 发布到 GitHub 时只推源码与文档；镜像、安装包、数据库、日志留在本地，
  理由见根目录 [`README.md`](../README.md) 的“发布范围”。

## 10. 尚未解决的问题

- PenTerm 通过物理 Home 键退出后仍被 AppUpdater 的 cbId 103 回调重新拉起，
  9.4.6 统一版本号后是否彻底消除仍需真机长按 Home 验证。
- 长按电源键会触发两次 `powerOff`：第一次被 miniapp 重启打断，属于系统级流程，
  应用侧暂未找到拦截点。
- WPE 没有可用的全局键盘后端时，程序化聚焦 textarea 只产生 web_input 请求，
  无法完成“点键盘按键 → 网页响应”的闭环。
- `netsurf/` 里的 NetSurf 方案只完成调研，未在真机上跑通。
