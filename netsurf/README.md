# NetSurf 可行性调研

NetSurf 是一个用 C 写的轻量浏览器（HTML5/CSS/JS），曾评估它作为 WPE WebKit 之外的备选方案。

- 上游：[netsurf-browser/netsurf](https://github.com/netsurf-browser/netsurf) / https://www.netsurf-browser.org/
- 许可：**GPL-2.0**（完整条款见上游源码树中的 COPYING）
- 本机保留：`netsurf_3.10.orig.tar.gz`、编译好的 arm64 `.deb`、`split_deb.py`（拆 ar 包）、
  `inspect.py`（解析 ELF 动态段，看 RUNPATH/NEEDED）
- **发布快照不包含上游源码树和 `.deb`**：它们是 GPL 源码与二进制分发物，
  体积大且另有许可义务，需要请直接从上游获取。

调研结论：Native fb 前端依赖与词典笔的 DRM 环境不完全契合，且维护成本高于继续使用 WPE，
因此没有继续推进。这里保留资料只是为了记录“为什么没走这条路”。
