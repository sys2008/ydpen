# 从词典笔取回的修复成果（2026-12-06）

本目录保存从已连接的词典笔（序列号 `ME81600009002960`，X7 Pro / Y02 / RK3562）直接
`adb pull` 回来的、已验证可用的修复产物。它们是**设备现状的快照**，不是重新生成的代码。

| 文件 | 设备原路径 | 大小 | 说明 |
|---|---|---:|---|
| `penterm/PenTerm-9.4.6.amr` | `/userdisk/skip_re/amr/PenTerm.amr` | 397,832 | 当前保活包，manifest 版本 9.4.6，appid `8001999000000001` |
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
526089c989b907ecdd2f56fb89b65a42  pen_file_chooser.c（已修复缩略图缓存键）
acdd2efa003703a6a9a946669131521e  libpenfilechooser.so（重新编译，76,616 字节）
a96f267d9edee53d2efae67aa1f458a4  run.sh（设备版）
ae1060a44a69419d5c60c1884bda0e72  index.js
c7e2f7dc1ed083c7b7ec885a7d2010d3  build.sh
aecc111ff2b78039d5ddd967a0b86a99  pen-netcheck.sh
6b543bd911271ad1347d91d313590fab  apt.sh
```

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
