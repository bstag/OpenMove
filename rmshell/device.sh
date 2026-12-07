#!/bin/sh
# Print the launcher profile for the tablet this script runs on.
requested=${1:-auto}
case "$requested" in
  auto|paper-pro|paper-pro-move) ;;
  *) echo "Unknown device profile: $requested" >&2; exit 2 ;;
esac

detected=
for path in /sys/devices/soc0/machine /proc/device-tree/model; do
  [ -r "$path" ] || continue
  model=$(tr -d '\000' < "$path" | tr '[:upper:]' '[:lower:]')
  case "$model" in
    *chiappa*) detected=paper-pro-move; break ;;
    *ferrari*) detected=paper-pro; break ;;
  esac
done

if [ "$requested" = auto ]; then
  if [ -z "$detected" ]; then
    echo 'Could not identify the tablet. Use --device paper-pro or --device paper-pro-move to select the model.' >&2
    exit 1
  fi
  requested=$detected
elif [ -n "$detected" ] && [ "$requested" != "$detected" ]; then
  echo "Selected device $requested does not match the detected device $detected." >&2
  exit 1
fi
printf '%s\n' "$requested"
