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
exec chroot /userdisk/debian env LC_ALL=C "$@"
