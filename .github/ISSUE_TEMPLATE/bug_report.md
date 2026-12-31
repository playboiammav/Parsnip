---
name: Bug Report
about: Report a rendering issue, crash, or Mali kernel fault on PanVK-Mali-Kbase
title: "[BUG] "
labels: bug
---

### Device & Kernel Info
- **Device / SoC:** (e.g., MediaTek Helio G99 / MT6789)
- **Mali GPU Model & Arch:** (e.g., Mali-G57 MC2 / `0x9093` / Valhall v9 JM)
- **Kernel & `mali_kbase` Version:** (output of `uname -a` and `cat /sys/module/mali_kbase*/version`)
- **Android Version:** (e.g., Android 14 / API 34)

### Driver & App
- **Release:** (e.g., `PanVK_Mali_Kbase_Universal_r3.zip`)
- **App / Emulator:** (e.g., Winlator / Eden / custom Vulkan test)
- **Environment Overrides:** (e.g., `PANVK_BCN=1`, `PANVK_NOAFBC=1`, `PANVK_DEBUG=...`)

### Description & Logs
Describe the issue and attach relevant `logcat` / `dmesg | grep -iE "mali|kbase|fault"` output.
