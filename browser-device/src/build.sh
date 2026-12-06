#!/bin/sh
set -e
cp /userdisk/pen_file_chooser.c /userdisk/debian/root/pen_file_chooser.c
chroot /userdisk/debian /bin/bash -lc 'cd /root && gcc -shared -fPIC -O2 -fno-stack-protector -pthread -o libpenfilechooser.so pen_file_chooser.c -ldl'
cp /userdisk/debian/root/libpenfilechooser.so /userdisk/libpenfilechooser.so
chmod 755 /userdisk/libpenfilechooser.so
R=/userdisk/secondary/miniapp/data/mini_app/pkg/8002482420830506/a/assets/wpe-runtime
cp /userdisk/libpenfilechooser.so "$R/libpenfilechooser.so"
chmod 755 "$R/libpenfilechooser.so"
echo "--- dynamic ---"
chroot /userdisk/debian /bin/bash -lc 'cd /root && readelf -d libpenfilechooser.so' | grep -E 'NEEDED|SONAME' || true
echo "--- exported ---"
chroot /userdisk/debian /bin/bash -lc 'cd /root && readelf --dyn-syms libpenfilechooser.so' | grep -E 'webkit_web_view|pen_file|on_run' || true
ls -la "$R/libpenfilechooser.so"
