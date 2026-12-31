# Legal Notice, Copyright & Third-Party Attributions

**Copyright © 2026-2027 Ammar Ashraf**

---

## 1. Original Authorship & Ownership

All original Parsnip components created for this project are authored and owned by **Ammar Ashraf** and released under the **MIT License** (`SPDX-License-Identifier: MIT`; see [LICENSE](LICENSE)):

- **`kbase_kmod` Backend (`src/panfrost/lib/kmod/kbase_kmod.c`):** Userspace `/dev/mali0` (`mali_kbase`) JM and CSF kernel backend, multi-SoC atom layout auto-probing (`mtk72`, `arm72`, `arm64`, `kirin56`), async completion reader thread, `/dev/dma_heap` placed-memory allocator, process-global syncobj table, CSF multi-uAPI probing, and driver-side telemetry.
- **Built-In GPU BC1–BC7 & Compatibility Engine (`panvk_bcn_builtin.c`, `libVkLayer_mali_compat`, `layer/bcn_shaders/*.comp`):** Dual-mode Android `HMI` + Khronos ICD wrapper, Block-4×4 Turbo BC1–BC7 compute decoders, `PANVK_BC_MODE=lowmem`, compute `CopyImage`/`BlitImage`, depth-only compute blit (`bcn_depth_blit.comp`), `PARSNIP_FP16_CLAMP`, `PARSNIP_MSAA2X_FALLBACK`, and `parsnip_env.txt` loader.
- **Android API-29 Standalone Shims (`kbase_standalone_shims.c`):** C11 `<threads.h>` shims over `pthread@LIBC` (API 21) and zero-Termux-dependency link shims.
- **Android / MediaTek / Huawei Kirin WSI & Gralloc Patches:** `vk_android_pick_dmabuf_fd()`, Kirin AFBC guards, depth-transfer AFBC fix, SurfaceFlinger `-1` fence fix, and adaptive RAM-tier heap + live `/proc/meminfo` `VK_EXT_memory_budget`.
- **Diagnostic Tools, Bare-Metal Clients, Tests, Packaging & Documentation:** `parsnip-probe`, `baremetal/*`, `tests/*`, build scripts, Termux installer, Magisk/KernelSU systemless module scripts, `README.md`, `docs/ARCHITECTURE.md`, and `docs/AUDIT_100_ISSUES.md`.

---

## 2. Third-Party & Upstream Attributions

Parsnip builds upon and integrates the following open-source projects, each governed by its own license:

| Component | Upstream Project / Authors | License |
|---|---|---|
| **Mesa 3D / Panfrost / PanVK** | Mesa 3D Contributors & Collabora Ltd. | MIT / Expat |
| **Vulkan API Headers & Registry** | The Khronos Group Inc. | Apache-2.0 / MIT |
| **Linux Kernel `mali_kbase` UAPI Constants** | Linux Kernel / ARM Mali Kernel Driver UAPI | `GPL-2.0 WITH Linux-syscall-note` |

---

## 3. Clean-Room Open-Source Statement

Parsnip is a **100% open-source, clean-room implementation**. Release packages contain **zero proprietary binaries, firmware blobs, or copyrighted code** from Arm Ltd., MediaTek, Samsung Electronics, Google LLC, Huawei Technologies, or Unisoc.

---

## 4. Trademark Disclaimers

*ARM*, *Mali*, *Bifrost*, *Valhall*, *Immortalis*, *Vulkan*, *Android*, *MediaTek*, *Helio*, *Dimensity*, *Samsung*, *Exynos*, *Google*, *Tensor*, *Huawei*, *Kirin*, *Unisoc*, and *Rockchip* are trademarks or registered trademarks of their respective owners. Parsnip is an independent open-source project and is not affiliated with, sponsored by, or endorsed by any of these entities.

---

## 5. Warranty & Limitation of Liability

THIS SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES, OR OTHER LIABILITY, INCLUDING DATA LOSS, DEVICE INSTABILITY, OR BOOT ISSUES.

- **Optional Root Systemless Module (`Parsnip_Magisk_SystemWide_*.zip`):** Provided strictly for advanced rooted users. While the module uses systemless Magisk/KernelSU/APatch overlays and never modifies the physical `/vendor` partition, replacing a system-wide Vulkan HAL may cause SystemUI instability on untested ROMs. Always ensure you know how to enter Magisk/KernelSU Safe Mode before flashing.
