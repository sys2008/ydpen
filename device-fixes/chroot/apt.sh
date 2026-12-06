#!/bin/sh
# Debian bookworm arm64 chroot helper for Youdao X7 Pro
# Usage: /userdisk/apt.sh apt-get update
#        /userdisk/apt.sh apt-get install <pkg>
#        /userdisk/apt.sh bash
chmod 666 /dev/null 2>/dev/null
mount -t proc proc /userdisk/debian/proc 2>/dev/null
mount -t sysfs sysfs /userdisk/debian/sys 2>/dev/null
mount -o bind /dev /userdisk/debian/dev 2>/dev/null
mount -t devpts devpts /userdisk/debian/dev/pts 2>/dev/null
cp /etc/resolv.conf /userdisk/debian/etc/resolv.conf

# Expose the host root filesystem inside the chroot as /root/ydpen
# (plain bind mount, not rbind: /userdisk/debian lives under / and an
#  rbind would recurse into the chroot itself)
mkdir -p /userdisk/debian/root/ydpen 2>/dev/null
grep -q ' /userdisk/debian/root/ydpen ' /proc/mounts || \
	mount -o bind / /userdisk/debian/root/ydpen 2>/dev/null

# Interactive-friendly environment:
#  - HOME=/root so bash reads /root/.bashrc and opencode finds ~/.config / ~/.local
#  - PATH includes /root/.opencode/bin so `opencode` works without full path
#  - TERM=xterm-256color for the TUI (terminfo present in the chroot)
#  - UTF-8 locale instead of LC_ALL=C
#  - cwd=/root instead of inheriting an invalid host cwd
# Any VAR=value the caller passes still wins, because env applies args left to right.
exec chroot /userdisk/debian env -C /root \
	HOME=/root \
	PATH=/root/.opencode/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
	TERM=xterm-256color \
	LANG=C.UTF-8 \
	LC_ALL=C.UTF-8 \
	SHELL=/bin/bash \
	"$@"
