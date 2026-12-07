#!/bin/sh
# Copy OpenMove to the tablet and (re)install the services.
. "$(dirname "$0")/common.sh"
set -e
usage() {
  echo 'Usage: scripts/deploy.sh [--device auto|paper-pro|paper-pro-move] [--default | qml]'
}

device=auto
startup=
mode=full
while [ "$#" -gt 0 ]; do
  case "$1" in
    --device)
      [ "$#" -ge 2 ] || { usage >&2; exit 2; }
      device=$2
      case "$device" in auto|paper-pro|paper-pro-move) ;; *) usage >&2; exit 2 ;; esac
      shift ;;
    --default) startup=--default ;;
    qml) mode=qml ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
  esac
  shift
done
[ "$mode" = full ] || [ -z "$startup" ] || { usage >&2; exit 2; }
cd "$REPO"
if [ "$mode" = full ] && [ ! -x rmshell/rmshell ]; then
  echo 'build first: rmshell/build.sh' >&2
  exit 1
fi
device=$(rm_ssh sh -s -- "$device" < rmshell/device.sh)
case "$device" in paper-pro|paper-pro-move) ;; *) echo 'Unexpected tablet profile' >&2; exit 1 ;; esac
echo "Device: $device"
if [ "$mode" = qml ]; then
  tar czf - -C rmshell qml | rm_ssh 'mkdir -p /home/root/rmshell && tar xzf - -C /home/root/rmshell && systemctl restart rmshell 2>/dev/null; echo "QML updated"'
  exit 0
fi
echo "launcher -> $RM_HOST:/home/root/rmshell"
rm_ssh 'mkdir -p /home/root/rmshell /home/root/rmnews'
tar czf - -C rmshell qml units device.sh install.sh uninstall.sh rmreturn ai.conf | rm_ssh 'tar xzf - -C /home/root/rmshell'
# the running binary is busy: copy next to it and rename
rm_ssh 'cat > /home/root/rmshell/rmshell.new && chmod +x /home/root/rmshell/rmshell.new && mv /home/root/rmshell/rmshell.new /home/root/rmshell/rmshell' < rmshell/rmshell
[ -f rmshell/config.json ] && rm_ssh 'cat > /home/root/rmshell/config.json' < rmshell/config.json
# DejaVu Sans (free licence) has the chess pieces, card suits and symbols the stock fonts lack
if ! rm_ssh '[ -s /home/root/rmshell/fonts/DejaVuSans.ttf ]'; then
  T=$(mktemp -d)
  curl -sL --fail -o "$T/dv.tar.bz2" https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2
  tar xjf "$T/dv.tar.bz2" -C "$T"
  rm_ssh 'mkdir -p /home/root/rmshell/fonts'
  rm_ssh 'cat > /home/root/rmshell/fonts/DejaVuSans.ttf' < "$T/dejavu-fonts-ttf-2.37/ttf/DejaVuSans.ttf"
  rm_ssh 'cat > /home/root/rmshell/fonts/DejaVu-LICENSE' < "$T/dejavu-fonts-ttf-2.37/LICENSE"
  rm -rf "$T"
fi
rm_ssh "cd /home/root/rmshell && RM_DEVICE=$device sh install.sh $startup"
if [ -x rmnews/rmnews ]; then
  echo "news -> $RM_HOST:/home/root/rmnews"
  tar czf - -C rmnews rmnews units install.sh uninstall.sh feeds | rm_ssh 'tar xzf - -C /home/root/rmnews'
  rm_ssh '[ -f /home/root/rmnews/feeds.conf ]' || rm_ssh 'cat > /home/root/rmnews/feeds.conf' < rmnews/feeds.conf
  rm_ssh 'cd /home/root/rmnews && sh install.sh'
fi
echo "done. Optional extras: scripts/fetch-models.sh (offline AI), scripts/build-stockfish.sh, scripts/fetch-freedoom.sh"
