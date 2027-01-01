#!/system/bin/sh
# Parsnip Bootloop Guard Reset (runs after late_start service)
# Copyright (c) 2027 Ammar Ashraf — MIT License

COUNTER="/data/adb/parsnip_boot_count"

# Wait up to 180s for Android boot completion
I=0
while [ "$I" -lt 90 ]; do
  if [ "$(getprop sys.boot_completed)" = "1" ]; then
    echo "0" > "$COUNTER"
    exit 0
  fi
  sleep 2
  I=$((I + 1))
done
