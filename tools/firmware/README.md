# 固件镜像分析脚本

一组针对 2.2 GB OTA 镜像的一次性分析脚本，按用途分组：

| 类别 | 脚本 | 作用 |
|---|---|---|
| 定位 | `scan.py`、`scan2.py`、`scan_rom.py`、`scan_magics.py` | mmap 全文扫描关键字、文件 magic、ROM 特征 |
| 文件系统 | `scan_ext4.py`、`scan_fs2.py`、`scan_fs_strict.py` | 在镜像里查找 ext4 超级块/块组结构 |
| RKAF | `dump_rkaf.py`、`rkaf.py`～`rkaf4.py` | 解析 `0x59A26` 附近的 RKAF 头和条目 |
| 字符串 | `dump_ota_strings.py`、`find_ota.py`、`find_param.py`、`find_verify.py`、`inspect_name.py` | 找 OTA 域名、参数区、校验区、补丁位置 |
| 补丁/校验 | `patch.py`、`verify.py`、`check_serve.py` | 等长补丁、摘要校验、本地文件服务探测 |

## 使用注意

- 这些脚本最初是在一台 Windows 工作站上边实验边写的，**大量路径写死为
  `C:\Users\33972\ydpen\img\NOezAn9H.img` 等绝对路径**。换机器或换镜像时，请先改文件开头的
  `SRC` / `DST` / `p` 常量；建议改成基于 `Path(__file__).resolve().parents[2]` 的相对路径。
- 镜像很大，一律用 `mmap` 只读访问；`patch.py` 用 `shutil.copyfile` 复制后再定点写入，
  写完 `fsync` 才计算校验值。
- 补丁偏移 `0x85CE195F` 与原密码哈希只对本机这一份固件有效，换个版本要重新定位。
- 执行顺序建议：`verify.py`（验证解析正确）→ `patch.py`（生成补丁包）→ `verify.py` 的思路再验一次。

OTA 的完整上下文（抓包、重放、假服务器）见 [`../ota/README.md`](../ota/README.md)。
