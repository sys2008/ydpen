# 从词典笔取回的修复成果（2026-12-06）

本目录保存从已连接的词典笔（序列号 `ME81600009002960`，X7 Pro / Y02 / RK3562）直接
`adb pull` 回来的、已验证可用的修复产物。它们是**设备现状的快照**，不是重新生成的代码。

| 文件 | 设备原路径 | 大小 | 说明 |
|---|---|---:|---|
| `penterm/PenTerm-9.4.6.amr` | 上一版保活包 | 397,832 | manifest 版本 9.4.6，appid `8001999000000001` |
| `penterm/PenTerm-9.4.7.amr` | `/userdisk/skip_re/amr/PenTerm.amr` | 400,049 | **当前保活包**：基于设备 Dec 4 最新 C 源码，新增旋转按钮与滑动滚动修复 |
| `penterm/libjsapi_term.so` | `/userdisk/debian/root/libjsapi_term.so` | 460,320 | chroot 内 experimentation 用的插件版本（与 .amr 内 338,224 字节版本不同） |
| `browser/pen_file_chooser.c` | `/userdisk/pen_file_chooser.c` | 81,836 | 最终 shim 源码：图库/多选/相机预览/键盘穿透/captive portal/lite mode + 缩略图缓存键修复 |
| `browser/libpenfilechooser.so` | `/userdisk/libpenfilechooser.so` | 76,616 | 由上面源码在 chroot 内重新编译出的最终 .so（2026-12-06） |
| `browser/run.sh` | 浏览器包 `a/assets/wpe-runtime/run.sh` | 34,957 | 设备当前版本（相对仓库副本去掉了 `PEN_UPLOAD_PROBE=1`） |
| `browser/index.js` | 浏览器包 `a/index.js` | 12,733 | 默认页 `https://chat.deepseek.com/` |
| `browser/build.sh` | `/userdisk/build.sh` | 884 | chroot 内编译并部署 shim |
| `browser/pen-netcheck.sh` | `/userdisk/pen-netcheck.sh` | 2,940 | captive portal 探测脚本 |
| `chroot/apt.sh` | `/userdisk/apt.sh` | 1,517 | Debian chroot 入口 |

## 校验值（MD5）

```
f67ba81dea8b98eecf35d93b54e37532  PenTerm-9.4.6.amr
b40e53d32c8608332211e32af41dac87  PenTerm-9.4.7.amr（当前版本）
526089c989b907ecdd2f56fb89b65a42  pen_file_chooser.c（已修复缩略图缓存键）
acdd2efa003703a6a9a946669131521e  libpenfilechooser.so（重新编译，76,616 字节）
a96f267d9edee53d2efae67aa1f458a4  run.sh（设备版）
ae1060a44a69419d5c60c1884bda0e72  index.js
c7e2f7dc1ed083c7b7ec885a7d2010d3  build.sh
aecc111ff2b78039d5ddd967a0b86a99  pen-netcheck.sh
6b543bd911271ad1347d91d313590fab  apt.sh
```

## 2026-12-06 chroot 二次脱敏（最终版 539 MB）

复查已发布的 `debian-chroot-sanitized.tar.gz` 时发现 `/root/.local/state/opencode/`
下还有 `prompt-history.jsonl`（13 条提示词）、`model.json` 和 TUI 状态文件；
进一步检查又发现 `/root/ydpen` 是 `apt.sh` 把宿主 `/` bind mount 进 chroot 的入口，
打包时会跟着带上 2 GB+ 的 `/oem`，导致上一版膨胀到 2.5 GB。

最终打包时追加排除：`.local/state/opencode`、`.config/opencode`、`.cache/opencode`、
`root/ydpen`、`root/.cache`、`.bash_history`、`.ssh`、个人 png/jpg、socket/特殊文件。
结果：14,427 个条目、原始 tar 1.2 GB、gzip 539 MB，`gzip -t` 通过。
`/root` 现在只剩 opencode 可执行文件、tree-sitter 资源、编译工具与工作脚本。

## 2026-12-06 PenTerm 9.4.7（基于设备最新源码）

`term.c` / `term_vt.c` 来自设备 `/userdisk/debian/tmp/penterm-src-fixed/`（Dec 4），
页面 JS 在 9.4.6 基础上加入旋转按钮（0/90/180/270）、旋转后的触摸坐标反算，
以及 opencode 滑动滚动（滚轮事件串 + PgUp/PgDn 兜底）。详见
[`../docs/PENTERM_OPENCODE_CLICK.md`](../docs/PENTERM_OPENCODE_CLICK.md) 第 6 节。

## 2026-12-06 缩略图实时性修复

`pen_file_chooser.c` / `libpenfilechooser.so` 已更新为修复版：缩略图缓存键从
“索引 `N.jpg`”改为“`mtime_路径哈希_索引.jpg`”，并在每次生成图库快照时清理 24 小时前的旧缩略图。
新拍照后索引整体前移时不再命中旧的 `0.jpg`。真机验证：写入探针 `click:input[type=file]`
打开浮层后请求 `/thumb/0.jpg?t=1234567890`，返回 200 且生成
`1234567890_5129217223591926184_0.jpg`，旧缓存文件已被清理。

## 与仓库副本的关系

- `PenTerm-9.4.6.amr` 与 `pen-term/dist/terminal-9.4.6.amr` **MD5 相同**，说明仓库里的构建产物
  就是设备上正在用的版本。
- `pen_file_chooser.c` 与 `browser-device/src/pen_file_chooser_portal.c` **MD5 相同**，
  仓库里的源码就是设备上的最终版本。
- `libpenfilechooser.so` 比仓库里的 `libpenfilechooser_chroot.so` 新（后者是 11-28 的旧版本）。
- 设备上 `opencode` 可执行文件（261 MB）和照片、历史数据库、会话备份属于个人/大体积数据，
  **未取回到仓库，也不作为 release 附件**；`chroot/` 只保留脚本入口。

## 取回方式

```sh
MSYS_NO_PATHCONV=1 adb -s ME81600009002960 pull /userdisk/skip_re/amr/PenTerm.amr .
```

Git Bash 下必须加 `MSYS_NO_PATHCONV=1`，否则 `/userdisk/...` 会被 MSYS 改写成 Windows 路径。
ADB 断开时先 `printf 'ydpen2026\n' | adb -s <序列号> shell auth` 重新认证。
