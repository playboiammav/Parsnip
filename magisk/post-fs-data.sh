#!/system/bin/sh
# Parsnip Bootloop Protection Guard (runs early in post-fs-data)
# Copyright (c) 2027 Ammar Ashraf — MIT License

MODDIR="${0%/*}"
COUNTER="/data/adb/parsnip_boot_count"
LOGFILE="/data/adb/parsnip_bootguard.log"

COUNT=0
if [ -f "$COUNTER" ]; then
  RAW="$(cat "$COUNTER" 2>/dev/null)"
  case "$RAW" in
    ''|*[!0-9]*) COUNT=0 ;;
    *) COUNT="$RAW" ;;
  esac
fi

NEXT=$((COUNT + 1))
echo "$NEXT" > "$COUNTER"

if [ "$NEXT" -ge 2 ]; then
  touch "$MODDIR/disable"
  echo "$(date '+%Y-%m-%d %H:%M:%S'): boot_count=$NEXT >= 2 (previous boot did not complete); auto-disabled Parsnip module to restore stock Vulkan." >> "$LOGFILE"
fi
