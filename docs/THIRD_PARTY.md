# 第三方资源、参考项目与许可

本仓库是个人研究笔记与自写工具的集合。**发布到 GitHub 的快照不包含第三方项目源码树、
厂商固件、字体原文件或第三方 `.amr` 安装包**；下表说明思路、代码格式或运行时的来源。
各项目的准确许可以其官方仓库/发行版内置 LICENSE 为准。
下表于 **2026-12-06** 用 GitHub API 逐个核对过仓库存在性与许可证字段；
标注“未声明”的项目仓库中没有 LICENSE 文件，因此本仓库只把它们当作安装/兼容性样本，
不再分发其二进制。

## 一、直接参考或在本机使用过的项目

| 项目 | 地址 | 许可（以官方为准） | 在本仓库中的用途 |
|---|---|---|---|
| PenTerm（上游） | https://github.com/gwjcfls/pen-term | MIT | `pen-term/` 是本机修改版；PTY、自绘 VT、CJK 点阵、SSH、命令历史的实现来源 |
| youdao-browser-pen | https://github.com/wanfeng74/youdao-browser-pen | **未声明**（仓库无 LICENSE 文件） | WPE WebKit + DRM 浏览器方案；`browser-device/` 的适配对象，`.amr` 来自其 Releases |
| youdao-localsend | https://github.com/mcBill1/youdao-localsend | **未声明** | X 机型 LocalSend 安装包来源，用于验证 miniapp 安装流程 |
| doge-calculator | https://github.com/adogecheems/doge-calculator | **未声明** | 第三方 miniapp 安装包样本 |
| doge-reader | https://github.com/adogecheems/doge-reader | **未声明** | 同上 |
| doge-comic | https://github.com/adogecheems/doge-comic | **未声明** | 同上 |
| PenMods | https://github.com/PenUniverse/PenMods | GPL-3.0 | 第三方 mod runtime，作为框架能力参考 |
| NetSurf | https://github.com/netsurf-browser/netsurf · https://www.netsurf-browser.org/ | GPL-2.0（COPYING 明确；官方镜像，master 分支） | 轻量浏览器可行性调研；`netsurf/` 保留调研脚本，上游源码树不随仓库发布 |
| QuickJS | https://github.com/bellard/quickjs | MIT | `.js.bin` 字节码格式与 `JS_WriteObject` 的基础；`pen-term/tools/jsfmc.c` 使用其 API 与设备上打过补丁的库 |
| zlib | https://github.com/madler/zlib | zlib License | PNG 帧压缩（`crc32`/`compress2`）；`pen-term/src/zlib_min.h` 只声明 ABI，不分发库 |
| stb（stb_image / stb_image_write） | https://github.com/nothings/stb | Public Domain / MIT | `browser-device/src` 中缩略图生成、JPEG 预览与图像统计；头文件由设备 chroot 提供，未随仓库分发 |
| Pillow | https://github.com/python-pillow/Pillow | HPND | `pen-term/tools/mkfont.py`、`mkcjk.py`、`mkicon.py` 生成点阵与图标 |
| debootstrap | https://salsa.debian.org/installer-team/debootstrap | GPL-2.0-or-later | 在 `/userdisk` 构建 bookworm arm64 chroot，见 `tools/device/` |
| OpenCode | https://github.com/anomalyco/opencode · https://opencode.ai/ | MIT（多语言编程 agent，仓库 star 数很高） | 在 chroot 里通过官方安装脚本安装，在 PenTerm 的 PTY 里运行；本仓库不捆绑其 261 MB 可执行文件 |

## 二、字体资源

`pen-term/THIRD_PARTY.md` 有完整说明，摘要如下：

| 资源 | 来源 | 许可 | 分发形态 |
|---|---|---|---|
| `cmtt10.ttf`（Computer Modern Typewriter） | 笔上 LaTeX 资源目录 | GUST Font License | 只分发由它光栅化得到的 `font8x16.h` 位图派生数据；制表符/方块字符为程序化绘制 |
| `HarmonyOS_Sans_SC_Regular.ttf` | 笔上框架字体目录 | SIL Open Font License 1.1 | 只分发 16×16 单色位图派生数据 `font_cjk.h`，不含原字体文件 |

## 三、运行时依赖（仅说明，不随仓库分发）

设备固件或第三方包中提供、本仓库只调用其接口：WPE WebKit、Skia（`skia_raster_shm`）、
Mesa/GBM、GStreamer、OpenSSH、BusyBox、Falcon miniapp 框架。

其中 **Falcon miniapp 框架与 PenOS 为厂商私有组件**；`docs/` 下的 `am.md`、`cli.md`、
`life.md` 等是按公开资料整理的笔记，不是厂商原始文档，也不代表任何授权关系。

## 四、许可声明

- 本仓库自写代码：MIT（见 `pen-term/LICENSE` 及各目录说明）。
- 第三方代码/字体：保留各自许可与来源声明；若再分发，请自行核对上游 LICENSE 全文。
- 固件镜像、预置 `.amr`、字体原文件、设备日志均**不在发布快照中**。
