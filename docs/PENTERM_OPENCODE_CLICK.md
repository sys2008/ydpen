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
- **退出后自动重启（已彻底解决）**：设备 12-03/12-04 的排查最终定位到
  `pen-term/src/quickjs.h` 的 `JSRefCountHeader` 布局错误——插件把引用计数头算在对象指针
  前 4 字节，而系统 QuickJS 把 refcount 放在偏移 0。每次 `JS_DupValue`/`JS_FreeValue`
  都在悄悄破坏前一个堆块，最终在退出时 `JS_FreeContext`/`JS_RunGC` 的 `free()` 里触发
  “heap corruption” abort，表现为 miniapp 重启。修正 `quickjs.h` 后连续 3 轮
  “打开 PenTerm → Home 退出 → 再打开” 均保持同一 PID、无新 core。
  另外 `App.meta.version` 与 manifest 不一致会触发 AppUpdater 回调，9.4.6 起已统一。
- **编译注意事项**：`jsfmc` 需要 `LD_LIBRARY_PATH=/oem/YoudaoDictPen/output/libs:/usr/lib:/lib`；
  输出名必须是 `Component.js.bin`（写成 `Component.js.js.bin` 会导致“改了没生效”）；
  工具放在 `/userdisk/skip_re/tools/`，因为 `/tmp` 是 tmpfs。

## 5. 构建与安装

```sh
python tools/build_terminal.py --version 9.4.7 --install
adb push dist/terminal-9.4.7.amr /userdisk/
adb shell "miniapp_cli uninstall 8001999000000001"   # 必须卸载
adb shell "miniapp_cli install /userdisk/terminal-9.4.7.amr"
adb shell "miniapp_cli start 8001999000000001"
cp dist/terminal-9.4.7.amr /userdisk/skip_re/amr/PenTerm.amr   # 同步保活包
```

当前设备使用 9.4.7，MD5 `b40e53d32c8608332211e32af41dac87`；9.4.6 的 MD5 是 `f67ba81dea8b98eecf35d93b54e37532`，可从 [`../device-fixes/`](../device-fixes/README.md)
或本次 GitHub Release 直接下载。

## 6. 9.4.7：旋转按钮与滑动滚动（2026-12-06）

这一版**以词典笔上当前最新的源码为基础**：`term.c` / `term_vt.c` 直接取设备
`/userdisk/debian/tmp/penterm-src-fixed/`（Dec 4 版，含宽字符边界裁剪、越界保护和
`__attribute__((destructor))` 会话清理），页面 JS 在 9.4.6 的基础上修改。

- **旋转按钮**：顶栏新增 `旋0`，点击循环 0° → 90° → 180° → 270°。
  90/270 时把 24 列 × 60 行的 192×960 位图用 CSS `rotate` 塞进 960×192 视口；
  切换时调用 `vtResize` + `resize` 同步 PTY 行列。真机截图确认按钮标签变化且内容旋转。
- **旋转后触摸坐标**：`mapPoint()` 按角度把页面坐标反算到位图坐标，
  `toCell()` 用换算后的坐标；滑动方向也用起止点的位图坐标差计算，不再按屏幕方向硬编码。
- **滑动滚动 opencode**：原来一次滑动只发一个 SGR 滚轮事件，opencode/OpenTUI 经常无反应。
  现在按位移发 1～8 个滚轮事件，并补发 PgUp/PgDn（`ESC[5~` / `ESC[6~`）作为兜底。
  真机验证：在 opencode 会话里滑动前后截图 MD5 不同，内容确实滚动。
- 构建：`python tools/build_terminal.py --version 9.4.7 --install` 的等价步骤
  （设备上 `jsfmc` 编译 Component/app → `pack_amr.py` 打包），产物 `dist/terminal-9.4.7.amr`
  MD5 `b40e53d32c8608332211e32af41dac87`，已安装并同步到 keeper 包。

## 7. 仍待验证

物理 Home 键长按退出后是否还会被 AppUpdater 拉起，需要真机复验；如果仍发生，
应去处理 cbId 103 的回调，而不是继续改 PTY/键盘清理逻辑。
