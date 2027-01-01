#!/system/bin/sh
# Parsnip PanVK System-Wide Module Installer (Magisk / KernelSU / APatch)
# Copyright (c) 2027 Ammar Ashraf — MIT License

ui_print "=============================================="
ui_print " Parsnip PanVK Vulkan 1.4 Driver (v0.1.0-alpha.4)"
ui_print "=============================================="

# 1. Verify ARM64 ABI
ABI="$(getprop ro.product.cpu.abi)"
if [ "$ABI" != "arm64-v8a" ]; then
  abort "! Unsupported ABI: $ABI (arm64-v8a required)"
fi

# 2. Verify Mali GPU device node
if [ ! -e /dev/mali0 ]; then
  abort "! /dev/mali0 not found — this device does not appear to have an ARM Mali GPU"
fi

# 3. Auto-detect vendor Vulkan HAL filename
SRC_SO="$MODPATH/vulkan.panvk_kbase.so"
if [ ! -f "$SRC_SO" ]; then
  abort "! Missing vulkan.panvk_kbase.so in module package"
fi

TARGET_NAME=""
for cand in /vendor/lib64/hw/vulkan.*.so; do
  if [ -f "$cand" ]; then
    base="$(basename "$cand")"
    case "$base" in
      vulkan.mali.so|vulkan.mt*.so|vulkan.exynos*.so|vulkan.kirin*.so|vulkan.gs*.so|vulkan.ums*.so|vulkan.sp*.so|vulkan.s5e*.so|vulkan.universal*.so)
        TARGET_NAME="$base"
        break
        ;;
    esac
  fi
done

if [ -z "$TARGET_NAME" ]; then
  for cand in /vendor/lib64/hw/vulkan.*.so; do
    if [ -f "$cand" ]; then
      TARGET_NAME="$(basename "$cand")"
      break
    fi
  done
fi

if [ -z "$TARGET_NAME" ]; then
  TARGET_NAME="vulkan.mali.so"
fi

ui_print "- Detected vendor Vulkan HAL: $TARGET_NAME"
mkdir -p "$MODPATH/system/vendor/lib64/hw"
mv "$SRC_SO" "$MODPATH/system/vendor/lib64/hw/$TARGET_NAME"

# 4. Set permissions and SELinux context
chmod 0644 "$MODPATH/system/vendor/lib64/hw/$TARGET_NAME"
chcon u:object_r:same_process_hal_file:s0 "$MODPATH/system/vendor/lib64/hw/$TARGET_NAME" 2>/dev/null || true
chmod 0755 "$MODPATH/post-fs-data.sh" "$MODPATH/service.sh" "$MODPATH/uninstall.sh" 2>/dev/null || true

# 5. Reset bootloop counter on fresh install
mkdir -p /data/adb
echo "0" > /data/adb/parsnip_boot_count
chmod 0644 /data/adb/parsnip_boot_count

ui_print "- Installed systemlessly to /vendor/lib64/hw/$TARGET_NAME"
ui_print "- 2-bootloop auto-disable guard armed (/data/adb/parsnip_boot_count)"
