# PenTerm 在 chroot 里跑 opencode，并适配点击/滚轮

这是词典笔上最有代表性的一组修复：把一支词典笔变成能跑小型终端 AI 工具的开发机。

## 1. 整体链路

```
PenTerm miniapp（Falcon 框架）
  └─ 原生插件 forkpty() → PTY → /bin/sh -i
       └─ /userdisk/apt.sh  → chroot /userdisk/debian（arm64 Debian bookworm）
            └─ /root/.opencode/bin/opencode  → OpenTUI 全屏 TUI
```

设备根分区是只读 erofs，所有东西都装在 `/userdisk`。chroot 的搭建方式见
[`DEV_EXPERIENCE.md`](DEV_EXPERIENCE.md) 第 7 节，`tools/device/apt-chroot.sh` 是入口脚本。

chroot 内 opencode 是通过官方安装脚本装进去的（设备 `.bash_history` 里多次出现
`curl -fsSL https://opencode.ai/v2/install | bash` 和 `opencode`）。在 PenTerm 里进入
chroot 后直接运行 `opencode` 即可打开全屏 TUI。

## 2. 为什么必须自己画终端

Falcon 框架的 `<text>` 是比例字体，实测 `i`×61=241px、`M`×61=790px、`0`×61=547px，
`top`、`vim`、opencode 这类按列对齐的程序会完全错乱。PenTerm 的做法是：

```
PTY 输出 → VT/ANSI 解析 → cols×rows 字符网格 → 8×16 / 16×16 点阵 → PNG → <image>
```

每帧写新文件名绕开框架图片 URL 缓存；reader 线程写环形缓冲，绝不跨线程回调 JS。
字体用笔上自带的 `cmtt10.ttf`（真等宽）光栅化成 `font8x16.h`，中文用 16×16 点阵表。

## 3. 点击/滚轮适配（关键修复）

opencode 的 TUI 启用了 SGR 鼠标协议（`?1000/?1002/?1006`），期望收到
`ESC[<b;col;rowM` / `ESC[<b;col;rowm`。PenTerm 原本只把上下滑接到
`term.vtScroll()` 做历史回看，且 9.3.2 起刻意“点终端画面不弹键盘”，所以点击和滚轮完全无效。

修复在 `pen-term/src/component.js`：

| 函数 | 作用 |
|---|---|
| `mouseMode()` | 只在 `term.vtInfo().alt` 为真（全屏备用屏，即 opencode 这类 TUI）时启用鼠标协议 |
| `evPoint()` | 读取 Falcon touch 事件的 `pageX/pageY` |
| `toCell()` | `pageY` 含 28px 顶栏，必须减去再除以 16 得到终端行；X 按 8px/列 |
| `sendMouse()` | 注入 SGR 序列：左键 b=0（press+release），滚轮下/上 b=65/64 |
| `onTouch*` | 全屏时轻点转左键、上滑转滚轮下、下滑转滚轮上；普通 shell 保留 `vtScroll` 回看 |

坐标校准来自真机注入：用 `/dev/input/event4` 的 MT 协议发 `BTN_TOUCH` +
`ABS_MT_TRACKING_ID`（只发 `ABS_MT_POSITION` 会被内核过滤），读回 `pageY` 与
终端行号对照。验证结果是点击 opencode 输入框成功弹出 “Working directory” 对话框，
上滑触发滚轮事件并使画面变化，`alt=1` 与坐标日志均正确。

## 4. 配套修复

- **缺字方框**：opencode 里的 `· • … ┃ ┹` 曾显示为 tofu。用临时调试插件把未知码点写到
  宿主 `/tmp/missing_glyphs.txt`，捕获后补进 `font8x16.h` 的 `g_font_special[]`，
  并同步更新 `tools/mkfont.py` 的 `SPECIALS`，防止重新生成时丢失。
- **退出后自动重启**：`onDestroy` 后 Pin 被换掉，最后定位到 AppUpdater 的版本回调
  （`[APP_UPD] ... oldversion(9.4.5)` → cbId 103 → `onLaunch`）。把 `app.js` 的
  `App.meta.version` 从 8.3.0 改成与 manifest 一致的 9.4.6 后发布 9.4.6。
  同时补了 `unsubscribeInput()` 与会话清理，避免重复订阅总线导致 miniapp 崩溃。
- **编译注意事项**：`jsfmc` 需要 `LD_LIBRARY_PATH=/oem/YoudaoDictPen/output/libs:/usr/lib:/lib`；
  输出名必须是 `Component.js.bin`（写成 `Component.js.js.bin` 会导致“改了没生效”）；
  工具放在 `/userdisk/skip_re/tools/`，因为 `/tmp` 是 tmpfs。

## 5. 构建与安装

```sh
python tools/build_terminal.py --version 9.4.6 --install
adb push dist/terminal-9.4.6.amr /userdisk/
adb shell "miniapp_cli uninstall 8001999000000001"   # 必须卸载
adb shell "miniapp_cli install /userdisk/terminal-9.4.6.amr"
adb shell "miniapp_cli start 8001999000000001"
cp dist/terminal-9.4.6.amr /userdisk/skip_re/amr/PenTerm.amr   # 同步保活包
```

设备上当前正在使用的包与仓库 `dist/terminal-9.4.6.amr` 的 MD5 完全一致
（`f67ba81dea8b98eecf35d93b54e37532`），可从 [`../device-fixes/`](../device-fixes/README.md)
或本次 GitHub Release 直接下载。

## 6. 仍待验证

物理 Home 键长按退出后是否还会被 AppUpdater 拉起，需要真机复验；如果仍发生，
应去处理 cbId 103 的回调，而不是继续改 PTY/键盘清理逻辑。
