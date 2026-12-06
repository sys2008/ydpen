# 从零运行手册：把一支词典笔变成开发机

本文回答“所有东西到底怎么从头跑起来”。两条路线：

- **路线 A（推荐）**：直接用 GitHub Release 里的现成包和 chroot 快照，半小时内复现当前设备状态。
- **路线 B**：从源码重建，适合要改功能的情况，需要额外工具链。

设备前提：有道词典笔 X7 Pro / Y02 板（RK3562，aarch64），adb shell 为 root。
其他机型路径与 appid 可能不同。

---

## 0. 主机准备

```sh
# Windows + Git Bash 需要：
adb version                 # Android platform-tools
python --version            # 3.x
python -c "import PIL"      # Pillow（生成点阵字库用）
node --version              # OTA 工具链用
gh --version                # 下载 Release 附件用
tar --version | head -1     # 解压 chroot 快照
```

Windows 上有两个反复出现的坑：

```sh
# 1) 设备路径被 MSYS 改写 → 所有 adb 命令加 MSYS_NO_PATHCONV=1
MSYS_NO_PATHCONV=1 adb -s <序列号> shell 'ls /userdisk'

# 2) git / curl 的 schannel 吊销检查失败
GIT_SSL_NO_VERIFY=true git -c http.sslVerify=false -c http.schannelCheckRevoke=false clone <url>
curl --ssl-no-revoke -L -o file <url>
```

建议设置 `export PEN_SERIAL=ME81600009002960`，下文用 `$PEN_SERIAL`。

---

## 1. 连接设备并认证

```sh
adb devices -l
# ME81600009002960  device   ← 有时会出现 emulator-5554，所有命令必须显式 -s

printf 'ydpen2026\n' | adb -s $PEN_SERIAL shell auth
adb -s $PEN_SERIAL shell id
# uid=0(root) gid=0(root) groups=0(root)
```

`miniapp_cli Error connect` 的处理：

```sh
adb -s $PEN_SERIAL shell 'rm -f /var/run/miniapp-dbg.socket'
adb -s $PEN_SERIAL shell 'pkill miniapp'      # guardian_run 会自动重启
adb -s $PEN_SERIAL shell 'cat /tmp/MiniappCreateFinishFlag'
# 等出现 Finish 后再试 miniapp_cli
```

---

## 2A. 路线 A：恢复发布的 chroot 快照（最快）

从 [Release](https://github.com/sys2008/ydpen/releases/tag/v2026.12.06-device-fixes)
下载 `debian-chroot-sanitized.tar.gz`，然后：

```sh
MSYS_NO_PATHCONV=1 adb -s $PEN_SERIAL push debian-chroot-sanitized.tar.gz /userdisk/
adb -s $PEN_SERIAL shell 'cd /userdisk && tar -xzf debian-chroot-sanitized.tar.gz'
adb -s $PEN_SERIAL shell 'ls /userdisk/debian/etc/debian_version'
# bookworm/sid 之类的版本号即解压成功
```

压缩包根目录是 `debian/`，所以必须在 `/userdisk` 下解压。
快照是**脱敏版**：opencode 会话库、shell 历史、个人图片和配置缓存已移除，
需要按第 4 节重装 opencode。

## 2B. 路线 B：从 debootstrap 构建 chroot

在设备上（约 31 分钟 + 10 分钟）：

```sh
# 1) 取得 debootstrap（设备无包管理器，手工解 .deb）
cd /userdisk/tools
# 下载 1.0.128+nmu2+deb12u2 的 .deb；ar x 后 gzip -dc data.tar.* | tar -xf -
# 注意 BusyBox tar 没有 -z，tar -axf 会报 invalid tar magic

# 2) 两阶段构建
/userdisk/tools/usr/sbin/debootstrap --arch=arm64 --foreign bookworm /userdisk/debian http://deb.debian.org/debian
chroot /userdisk/debian /debootstrap/debootstrap --second-stage

# 3) 入口脚本：把 tools/device/apt-chroot.sh 放到 /userdisk/apt.sh
chmod 755 /userdisk/apt.sh
/userdisk/apt.sh apt-get update
/userdisk/apt.sh apt-get install -y curl git ca-certificates
```

关键细节：设备 `/dev/null` 默认是 660，apt-key 会报 permission denied；
`apt-chroot.sh` 开头已 `chmod 666 /dev/null`。脚本还会挂载 proc/sys/dev/devpts
并复制 `resolv.conf`。

---

## 3. 安装 PenTerm（Release 现成包）

```sh
adb -s $PEN_SERIAL push PenTerm-9.4.7.amr /userdisk/
adb -s $PEN_SERIAL shell 'miniapp_cli uninstall 8001999000000001'   # 必须卸载
adb -s $PEN_SERIAL shell 'miniapp_cli install /userdisk/PenTerm-9.4.7.amr'
adb -s $PEN_SERIAL shell 'miniapp_cli start 8001999000000001'
# 同步保活包，防止重启后被清理
adb -s $PEN_SERIAL shell 'cp /userdisk/PenTerm-9.4.7.amr /userdisk/skip_re/amr/PenTerm.amr'
```

启动参数不要加 `--index`（CLI 会把它当页面名）。升级时必须先卸载：
覆盖安装不会重新解包原生库。

### 从源码重建 PenTerm

依赖：zig（aarch64-linux-gnu.2.29 target）、设备上的 `quickjs.h` + `libquickjs.so`、
`libz.so.1`、设备上的 `jsfmc`（`/userdisk/skip_re/tools/jsfmc`）、Python + Pillow。

```sh
python tools/build_terminal.py --version 9.4.7 --install
```

注意仓库里的 `build_terminal.py` 仍引用原作者工作区的绝对路径
（`tools/platform-tools/adb.exe`、`miniapps/terminal/src`、zig 与 quickjs 目录），
换机器时先按文件头部常量改成自己的路径。`build_terminal.py` 的四步是：
zig 编译 `.so` → 设备上 `jsfmc` 编译 `.js.bin` → `pack_amr.py` 打包 → 安装并同步保活包。

`jsfmc` 的两个坑：必须带 `LD_LIBRARY_PATH=/oem/YoudaoDictPen/output/libs:/usr/lib:/lib`；
输出名必须是 `Component.js.bin` 这类完整模块名，多写一个 `.js` 会导致“改了没生效”。

---

## 4. 在 chroot 里安装并运行 opencode

```sh
adb -s $PEN_SERIAL shell '/userdisk/apt.sh bash'
# 以下在 chroot 内执行：
curl -fsSL https://opencode.ai/v2/install | bash
export PATH=/root/.opencode/bin:$PATH
opencode --version
opencode
```

安装包约 261 MB，装完后在 PenTerm 的 PTY 里直接敲 `opencode` 即进入全屏 TUI。
PenTerm 的圆点/方块乱码、点击与滚轮适配见
[`PENTERM_OPENCODE_CLICK.md`](PENTERM_OPENCODE_CLICK.md)。

---

## 5. 浏览器与网页版 DeepSeek

```sh
# 1) 安装第三方浏览器本体（v1.5.8，约 209 MB，/data/local/tmp 放不下）
adb -s $PEN_SERIAL push 8002482420830506.1_5_8.amr /userdisk/browser.amr
adb -s $PEN_SERIAL shell 'miniapp_cli install /userdisk/browser.amr'
adb -s $PEN_SERIAL shell 'miniapp_cli start 8002482420830506'   # 不加 --index
```

部署本次修复的 shim：

```sh
# stb_image.h / stb_image_write.h 从 nothings/stb 取到 chroot 的 /root/
adb -s $PEN_SERIAL push pen_file_chooser.c /userdisk/debian/root/
adb -s $PEN_SERIAL push build.sh /userdisk/build.sh
adb -s $PEN_SERIAL shell 'chmod +x /userdisk/build.sh && /userdisk/build.sh'
# build.sh 在 chroot 内 gcc -shared -fPIC 编译，并复制到浏览器包的 wpe-runtime 目录
```

`index.js` 里的 `DEFAULT_BROWSER_URL = 'https://chat.deepseek.com/'` 决定默认页；
`run.sh` 负责 DRM/旋转/GStreamer 环境和有界崩溃重启。当前设备版 `run.sh` 比仓库副本
少了 `PEN_UPLOAD_PROBE=1`，即探针默认关闭。详见
[`BROWSER_PORTAL_DEEPSEEK.md`](BROWSER_PORTAL_DEEPSEEK.md)。

---

## 6. 需要认证的 Wi-Fi（captive portal）

```sh
adb -s $PEN_SERIAL push pen-netcheck.sh /userdisk/pen-netcheck.sh
adb -s $PEN_SERIAL shell 'chmod +x /userdisk/pen-netcheck.sh'
adb -s $PEN_SERIAL shell 'sh /userdisk/pen-netcheck.sh'   # 打印认证页 URL；无输出=已联网
```

流程：页面加载失败 → 探测认证页 → 跳登录 → 连续两次探测正常后跳回原页面 →
写 `/userdisk/.pen_portal_done`（24 小时内不再重复认证）。
手工调试可写 `/userdisk/.pen_portal.url`（http/https/file:// URL），shim 会读一次并打开。

性能开关：`/userdisk/.pen_lite_mode` 存在时才注入精简 CSS。
设备上是 `.pen_lite_mode1`（名字不对），所以目前未生效；改名即可启用。

---

## 7. OTA 分析工具链（可选）

```sh
cd tools/ota
node capture-server.js          # 80/443 抓包 → requests.log
node replay.js [version]        # 重放真实服务器 → response.json
cd ../firmware
python verify.py                # 先用原镜像验证解析逻辑
python patch.py                 # 生成 patched.img + fake-response.json
cd ../ota
node fake-ota.js                # 80 返回伪造响应，14514 提供 patched.img
```

设备侧把 OTA 域名 hosts 劫持到 PC（本次是 `192.168.137.1`）。
镜像放在仓库根 `img/`；脚本已改为从 `__dirname` 上两级定位。

---

## 8. 验收清单

| 检查 | 预期 |
|---|---|
| `adb shell id` | `uid=0(root)` |
| `/userdisk/apt.sh apt-get update` | 无签名错误 |
| `opencode --version` | 输出版本号 |
| PenTerm 里 `top` / `vim` | 列对齐 |
| PenTerm 全屏 TUI 点击/滑动 | 弹出对话框 / 滚轮滚动；普通 shell 仍是历史回看 |
| `miniapp_cli start 8002482420830506` | 标题变为 `DeepSeek - 探索未至之境` |
| 点击输入框上传 | 出现图库浮层，日志 `chooser shown` |
| `sh /userdisk/pen-netcheck.sh` | 未认证时打印认证页 URL |
| `verify.py` | 整包与分片摘要全部 OK |

---

## 9. 已解决 / 仍未解决（2026-12-06 更新）

| 问题 | 状态 | 解决方案 / 证据 |
|---|---|---|
| PenTerm 退出后 miniapp 重启 | **已解决** | `quickjs.h` 的 `JSRefCountHeader` 布局错误导致堆破坏；修正后连续 3 轮 Home 退出保持同一 PID、无新 core |
| 长按电源键两次 powerOff | **已解决** | WPE 启动器覆盖 GPU 模式 → mali probe 失败/rmmod 留下悬空 notifier；修正 `gpu-runtime.sh` 的 GPU 模式读取后不再 panic |
| 旋转按钮与旋转后触摸错位 | **已解决（9.4.7）** | 顶栏 `旋0/90/180/270`；24×60 竖排位图 CSS 旋转；`mapPoint()` 反算坐标 |
| opencode 滑动不滚动 | **已解决（9.4.7）** | 滑动发 1～8 个 SGR 滚轮事件 + PgUp/PgDn 兜底；真机截图前后 MD5 不同 |
| 文件管理器缩略图不刷新 | **已解决（12-06）** | 缓存键改为 `mtime_路径哈希_索引.jpg`，并清理 24h 前旧缩略图 |
| 认证 Wi-Fi 每次重连都跳登录页 | **已解决** | `.pen_portal_done` 记住 24h；captive portal 自动跳转/返回 |
| `.pen_lite_mode1` 导致 lite mode 不生效 | **待处理（配置）** | shim 检查 `.pen_lite_mode`；把文件改名即可，不需要改代码 |
| WPE 无全局键盘后端 | **未解决** | 只能验证 request 生命周期，无法完成“点软键盘 → 网页响应”闭环 |
| NetSurf 方案 | **未继续** | 与 DRM/竖屏环境不契合，维护成本高于 WPE；资料留在 `netsurf/` |

脱敏 chroot 快照不含 opencode 会话库/提示词历史、SSH 密钥、个人图片、缓存和
`root/ydpen`（宿主根文件系统的 bind mount）；所有固件镜像、第三方 `.amr` 和原始
opencode `.db` 都不在仓库/Release 中。

## 10. 参考

所有步骤都建立在 [`THIRD_PARTY.md`](THIRD_PARTY.md) 列出的开源项目之上。
设备路径与 appid 来自 [`DEV_EXPERIENCE.md`](DEV_EXPERIENCE.md) 的实测记录。
