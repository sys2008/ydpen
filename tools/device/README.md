# 设备侧辅助脚本

| 文件 | 作用 |
|---|---|
| `apt-chroot.sh` | Debian bookworm arm64 chroot 入口。部署为设备上的 `/userdisk/apt.sh`，自动挂载 proc/sys/dev/devpts、复制 resolv.conf 后执行传入的命令 |
| `hotspot.ps1` / `hotspot2.ps1` | Windows 侧开启热点、让设备通过 PC 联网的 PowerShell 脚本（OTA 劫持实验用） |
| `setup-elevated.ps1` / `elevated.log` 相关 | Windows 侧提权/调试辅助；日志本身不发布 |

## 典型用法

把 `apt-chroot.sh` 内容放到设备的 `/userdisk/apt.sh` 后：

```sh
/userdisk/apt.sh apt-get update
/userdisk/apt.sh apt-get install tree
/userdisk/apt.sh bash
```

chroot 内部是 aarch64 Debian，BusyBox 用户态的限制依然存在：解压 `.deb` 要用
`gzip -dc data.tar.gz | tar -xf -`，不能用 `tar -z`。设备 `/dev/null` 默认是 660，
脚本开头会 `chmod 666 /dev/null`，否则 apt-key 无法写临时文件。

更完整的环境搭建记录见 [`../../docs/DEV_EXPERIENCE.md`](../../docs/DEV_EXPERIENCE.md)。
