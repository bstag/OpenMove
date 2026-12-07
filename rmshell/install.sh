#!/bin/sh
# Install the rmshell launcher on reMarkable OS. Safe to re-run (needed after an
# OS update, which replaces the system partition and its /etc).
#   sh install.sh            install; reMarkable home stays the startup screen
#   sh install.sh --default  also make the launcher the startup screen
set -e
D=/home/root/rmshell
cd $D
device=$(sh device.sh "${RM_DEVICE:-auto}")
chmod +x rmshell rmreturn
UNITS="rmshell.service rmshell-boot.service rmshell-fallback.service rmreturn.service rm-cpu-perf.service rmp2000.service"

# environment the epaper QPA needs: copy it from the running xochitl if we can
if P=$(pidof xochitl 2>/dev/null) && [ -n "$P" ]; then
  tr '\0' '\n' < /proc/$P/environ | grep -E '^(LANG|LC_)' > env.new || true
  [ -s env.new ] && mv env.new env || rm -f env.new
fi

install_to() {   # $1 = root of an /etc tree
  mkdir -p $1/systemd/system/xochitl.service.d $1/systemd/system/multi-user.target.wants
  for f in $UNITS; do cp units/$f $1/systemd/system/$f; done
  cp units/xochitl.service.d/rmshell.conf $1/systemd/system/xochitl.service.d/rmshell.conf
  ln -sf /etc/systemd/system/rmreturn.service $1/systemd/system/multi-user.target.wants/rmreturn.service
  ln -sf /etc/systemd/system/rmshell-boot.service $1/systemd/system/multi-user.target.wants/rmshell-boot.service
  ln -sf /etc/systemd/system/rmp2000.service $1/systemd/system/multi-user.target.wants/rmp2000.service
  ln -sf /etc/systemd/system/rm-cpu-perf.service $1/systemd/system/multi-user.target.wants/rm-cpu-perf.service
}
# /etc is a tmpfs-backed overlay: write the live copy and the real one underneath
install_to /etc
mount -o remount,rw /
mkdir -p /tmp/rmroot && mount --bind / /tmp/rmroot
install_to /tmp/rmroot/etc
sync; umount /tmp/rmroot; mount -o remount,ro / 2>/dev/null || echo "note: / stays writable until the next reboot"

profile=$(mktemp ./device.env.XXXXXX)
printf 'RMSHELL_DEVICE=%s\n' "$device" > "$profile"
mv "$profile" device.env
systemctl daemon-reload
systemctl restart rmreturn.service rmp2000.service
[ -e $D/cpu-fast.unset ] || { [ -e $D/cpu-fast ] || touch $D/cpu-fast; }   # full speed by default
systemctl start rm-cpu-perf.service
[ "$1" = "--default" ] && touch $D/enabled
echo "rmshell installed. Start it: systemctl start rmshell   (three-finger hold in reMarkable also works)"
[ -e $D/enabled ] && echo "launcher is the startup screen" || echo "reMarkable home is the startup screen (sh install.sh --default to change)"
