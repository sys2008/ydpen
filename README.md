# ydpen —— 有道词典笔逆向与工具链笔记

> 个人研究仓库，目标是搞清楚一台有道词典笔（X7 Pro / Y02 板 / RK3562 / PenOS 4.x）能做什么，
> 并把过程中写出来的脚本、踩过的坑和可复用的工具链整理成可读、可再实验的资料。
> 设备上的 Falcon miniapp 框架来自厂商，本仓库不分发任何厂商固件或私有资源。

## 这个仓库里有什么

| 目录 | 内容 | 发布到 GitHub？ |
|---|---|---|
| [`pen-term/`](pen-term/README.md) | 词典笔上的真 VT 终端：PTY + 自绘点阵 + CJK + SSH + 命令历史；含完整构建工具链 | 源码/文档发布，`.amr` 构建产物不发布 |
| [`browser-device/`](browser-device/README.md) | WPE 浏览器上的文件选择/拍照/键盘穿透 shim，以及真机适配脚本 | 源码发布，数据库、截图、`*.so` 不发布 |
| [`tools/ota/`](tools/ota/README.md) | OTA 抓包 → 重放 → 固件补丁 → 假服务器的完整链路 | 脚本发布，抓包数据不发布 |
| [`tools/firmware/`](tools/firmware/README.md) | 固件镜像扫描、RKAF 结构解析、补丁与校验脚本 | 发布 |
| [`tools/device/`](tools/device/README.md) | Debian chroot 入口、热点与提权辅助脚本 | 发布 |
| [`docs/`](docs/README.md) | Falcon 框架笔记、开发经验、第三方致谢、opencode 记录摘要 | 发布 |
| [`device-fixes/`](device-fixes/README.md) | 从词典笔取回的修复产物（PenTerm 9.4.7、浏览器 shim、chroot 脚本）及校验值 | 说明发布，二进制作为 Release 附件 |
| [`amr/`](amr/README.md) | 第三方 miniapp 安装包与下载脚本 | 只发布脚本与说明，不发布 `.amr` |
| [`netsurf/`](netsurf/README.md) | NetSurf 浏览器可行性调研资料 | 只发布说明与脚本，不发布上游源码树 |
| [`img/`](img/README.md) | 本地留存的两份 2.2 GB 固件镜像 | 不发布 |
| [`evidence/`](evidence/README.md) | 本机 hosts 备份、运行日志等一次性证据 | 不发布 |

## 发布范围（重要）

原始工作区里有 **约 5 GB 的已跟踪二进制**（两份 2.2 GB 固件镜像、199 MB 的浏览器安装包、
几十 MB 的会话数据库）以及设备相关的日志。它们超过 GitHub 的单文件 100 MB 限制，
也不适合公开分发。因此：

- GitHub 上发布的是**源码 + 文档 + 小工具**的整理快照；
- 大镜像、安装包、数据库、抓包结果、日志只留在本机磁盘，通过 `.gitignore` 排除；
- 需要第三方安装包时，请从下文“参考项目”的上游 Releases 自行获取，不要从本仓库取；
- 本地 Git 仓库仍保留完整历史，GitHub 上的仓库是一个干净的初始提交。

## 快速上手

完整的从零复现步骤见 [`docs/FROM_SCRATCH.md`](docs/FROM_SCRATCH.md)，包含 chroot 快照恢复、
源码重建 opencode / PenTerm / 浏览器 shim、captive portal、OTA 工具链和验收清单。

```sh
# 1. ADB 认证（设备 shell 是 root，密码通过 MD5 校验）
printf 'ydpen2026\n' | adb -s <设备序列号> shell sh /usr/bin/adbd_auth.sh

# 2. 安装 miniapp（覆盖安装不会重新解包原生库，必须先卸载）
adb -s <设备序列号> push app.amr /userdisk/
adb -s <设备序列号> shell "miniapp_cli uninstall <appid>"
adb -s <设备序列号> shell "miniapp_cli install /userdisk/app.amr"
adb -s <设备序列号> shell "miniapp_cli start <appid>"
```

Windows + Git Bash 下，传给 adb 的设备绝对路径会被 MSYS 转换破坏，需要加
`MSYS_NO_PATHCONV=1`，或在脚本内部用单引号包住路径。

## 主要成果

- **PenTerm**：在比例字体框架里用原生插件自绘 8×16 / 16×16 点阵，做到列对齐的真终端；
  支持本地 PTY、SSH、一键 sshd、滚动回看、命令历史与常用命令。9.4.7 新增
  0/90/180/270 旋转按钮、旋转后的触摸坐标反算，以及 opencode 会话滑动滚动。
- **浏览器文件/拍照桥**：通过 shim 接管 WebKit 的 file chooser，提供图库多选和相机预览，
  并解决竖屏方向、NV12 彩色、按钮溢出、键盘桥误判等问题。
- **OTA 链路**：完整走通抓包 → 重放取真实响应 → 修改固件内密码哈希 → 重算整包/分片校验 →
  本地假服务器喂给设备。
- **chroot 环境**：在只读 erofs 根分区上用 debootstrap 搭出 arm64 Debian，获得 apt 能力。

详细过程见 [`docs/DEV_EXPERIENCE.md`](docs/DEV_EXPERIENCE.md)；其中两项重点修复单独整理为
[`docs/PENTERM_OPENCODE_CLICK.md`](docs/PENTERM_OPENCODE_CLICK.md) 和
[`docs/BROWSER_PORTAL_DEEPSEEK.md`](docs/BROWSER_PORTAL_DEEPSEEK.md)。
设备实机验证过的安装包与 `.so` 以 Release 附件形式发布，取回清单见
[`device-fixes/README.md`](device-fixes/README.md)。

## 参考的开源项目

本仓库的实现思路、工具链和安装包大量站在这些项目的肩膀上，完整清单与许可见
[`docs/THIRD_PARTY.md`](docs/THIRD_PARTY.md)。其中最重要的几个：

- [gwjcfls/pen-term](https://github.com/gwjcfls/pen-term) —— PenTerm 上游，MIT
- [wanfeng74/youdao-browser-pen](https://github.com/wanfeng74/youdao-browser-pen) —— WPE WebKit 浏览器
- [netsurf-browser/netsurf](https://github.com/netsurf-browser/netsurf) —— NetSurf 浏览器（GPL-2.0）
- [bellard/quickjs](https://github.com/bellard/quickjs) —— `.js.bin` 字节码格式基础（MIT）
- [madler/zlib](https://github.com/madler/zlib) —— PNG 帧压缩（zlib 许可）
- [nothings/stb](https://github.com/nothings/stb) —— 图像解码/编码单头文件库

## 每次更新仓库 / Release 的标准操作（照做即可）

本地仓库保留了完整历史（约 5 GB 二进制），GitHub 上只放干净的源码/文档快照，
**两边 `main` 是无关历史**，所以不要在本地直接 `git push`。每次按下面五步来：

### 1. 本地改完先提交

```sh
cd C:/Users/33972/ydpen
git status --short
git add -A
git commit -m "简短说明本次改动"
```

### 2. 把文档/源码同步到 GitHub（干净快照）

```sh
R=C:/Users/33972/ydpen
rm -rf "$R/.publish-staging"
GIT_SSL_NO_VERIFY=true git -c http.sslVerify=false -c http.schannelCheckRevoke=false \
  clone -q https://github.com/sys2008/ydpen.git "$R/.publish-staging"
git -C "$R" archive HEAD | tar -x -C "$R/.publish-staging"
cd "$R/.publish-staging"
git add -A
git -c core.autocrlf=false commit -m "sync from workspace"
GIT_SSL_NO_VERIFY=true git -c http.sslVerify=false -c http.schannelCheckRevoke=false \
  push -q origin main
rm -rf "$R/.publish-staging"
```

`git archive HEAD` 只导出本地已跟踪文件，`.gitignore` 里的大二进制不会进仓库。

### 3. 取回设备产物（需要更新附件时）

```sh
export MSYS_NO_PATHCONV=1
S=ME81600009002960
printf 'ydpen2026\n' | adb -s $S shell auth       # adb 断开时先认证
adb -s $S pull /userdisk/skip_re/amr/PenTerm.amr device-fixes/penterm/PenTerm-9.4.7.amr
adb -s $S pull /userdisk/pen_file_chooser.c device-fixes/browser/pen_file_chooser.c
adb -s $S pull /userdisk/libpenfilechooser.so device-fixes/browser/libpenfilechooser.so
```

取整个 chroot **不要** `adb pull` 目录（断链 symlink/socket 会失败）；在设备上打成 tar 再拉，
并用 `--exclude` 脱敏：

```sh
adb -s $S shell 'cd /userdisk && tar -cf /userdisk/debian-chroot-sanitized.tar \
  --exclude="debian/root/.local/share/opencode" --exclude="debian/root/.bash_history" \
  --exclude="debian/root/.config/opencode" --exclude="debian/root/.cache" \
  --exclude="debian/root/.ssh" --exclude="debian/root/*.png" --exclude="debian/root/*.jpg" \
  --exclude="debian/var/run/*" --exclude="debian/run/*" --exclude="debian/dev/*" \
  --exclude="debian/proc/*" --exclude="debian/sys/*" debian'
adb -s $S pull /userdisk/debian-chroot-sanitized.tar .chroot-staging/
gzip -6 -c .chroot-staging/debian-chroot-sanitized.tar > .chroot-staging/debian-chroot-sanitized.tar.gz
gzip -t .chroot-staging/debian-chroot-sanitized.tar.gz   # 必须输出 OK
```

### 4. 更新 Release 附件和说明

```sh
TAG=v2026.12.06-device-fixes
gh release upload "$TAG" device-fixes/browser/libpenfilechooser.so --clobber
gh release upload "$TAG" .chroot-staging/debian-chroot-sanitized.tar.gz --clobber
gh release edit "$TAG" --notes-file release-notes.md
gh api repos/sys2008/ydpen/releases/tags/"$TAG" --jq '[.assets[].name]'
```

`--clobber` 表示同名附件覆盖更新；不写就无法重复上传。

### 5. 修设备端 shim 并验证（本次缩略图 bug 的做法）

```sh
# 改 browser-device/src/pen_file_chooser_portal.c，然后部署到设备并重新编译 .so
cp browser-device/src/pen_file_chooser_portal.c device-fixes/browser/pen_file_chooser.c
adb -s $S push device-fixes/browser/pen_file_chooser.c /userdisk/pen_file_chooser.c
adb -s $S shell '/userdisk/build.sh'                       # chroot 内 gcc 编译并部署
adb -s $S pull /userdisk/libpenfilechooser.so device-fixes/browser/libpenfilechooser.so

# 重载浏览器并验证缩略图缓存键
adb -s $S shell 'miniapp_cli start 8002482420830506'
adb -s $S shell 'printf "click:input[type=file]" > /userdisk/pen-upload.probe'
adb -s $S shell 'curl -s -o /dev/null -w "%{http_code}\n" \
  "http://127.0.0.1:18765/thumb/0.jpg?t=1234567890"'       # 期望 200
adb -s $S shell 'ls /userdisk/Pictures/.pen-thumbs | grep 1234567890'
adb -s $S shell 'printf "click:.pen-choice-cancel" > /userdisk/pen-upload.probe'
```

更多细节和完整命令见 [`docs/FROM_SCRATCH.md`](docs/FROM_SCRATCH.md)。

## 许可与免责声明

自己编写的代码采用 MIT 许可（见 [`pen-term/LICENSE`](pen-term/LICENSE) 中各子项目的声明）；
引用的第三方项目按各自许可执行，详见 [`docs/THIRD_PARTY.md`](docs/THIRD_PARTY.md)。

这是个人技术研究报告，与有道/网易无任何隶属或授权关系。仓库不包含厂商固件、私有字体文件
或预置应用源码；文中出现的设备路径、appid、接口名称仅用于说明兼容性与复现实验。
