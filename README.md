<p align="center">
  <img src="assets/banner.png" alt="Parsnip — Mesa 27 PanVK over Android /dev/mali0" width="100%">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Vulkan-1.4.370-E11D48?style=for-the-badge&logo=vulkan&logoColor=white" alt="Vulkan 1.4.370">
  <img src="https://img.shields.io/badge/Mesa-27.0.0--devel-7C3AED?style=for-the-badge" alt="Mesa 27">
  <img src="https://img.shields.io/badge/Android-arm64--v8a-10B981?style=for-the-badge&logo=android&logoColor=white" alt="Android arm64-v8a">
  <img src="https://img.shields.io/badge/Mali_Universal-v6--v14_JM%2BCSF-06B6D4?style=for-the-badge" alt="Mali v6-v14 JM+CSF">
  <img src="https://img.shields.io/badge/Root-Not_Required-F59E0B?style=for-the-badge" alt="Zero Root">
  <img src="https://img.shields.io/badge/License-MIT-3B82F6?style=for-the-badge" alt="MIT License">
</p>

> [!IMPORTANT]
> **Parsnip v7.0 (`r9`) — True Universal `v6–v14` (Bifrost + Valhall JM + Valhall/5th-Gen CSF)** is a standalone, zero-root, OOM-proof, open-source **Mesa 27 PanVK Vulkan 1.4.370** driver for stock Android `/dev/mali0` kernels — combining all **8 ARM Mali architectures (`v6, v7, v9, v10, v11, v12, v13, v14`)**, **True `dma-buf`-Backed `VK_EXT_map_memory_placed` + `vkGetMemoryFdKHR`**, **Dynamic RAM Heap**, **Built-In GPU BC1–BC7**, and **slash-free Bannerlator/Winlator `meta.json`** in ONE `13 MiB` zero-dependency Android HAL binary.

> [!TIP]
> **Quick Install:** Download [`Parsnip_Universal_r9.zip`](release/Parsnip_Universal_r9.zip) (Winlator / Bannerlator / GameNative / Eden / Dolphin / PPSSPP) or [`Parsnip_Universal_r9_ARMSX2.zip`](release/Parsnip_Universal_r9_ARMSX2.zip) (`libvulkan_freedreno.so` for ARMSX2) from the [v7.0-r9 Release](https://github.com/playboiammav/Parsnip/releases/tag/v7.0-r9). No root, no kernel patches, and no separate Vulkan layer required.

---

## Why Parsnip Exists

Adreno devices on Android have long enjoyed **Mesa Turnip** running directly over Qualcomm's proprietary `/dev/kgsl-3d0` kernel driver. ARM Mali devices had no equivalent: upstream Mesa PanVK requires a mainline Linux DRM `panfrost`/`panthor` kernel, while stock Android phones ship with Arm's proprietary `mali_kbase` character device (`/dev/mali0`) and closed-source `libGLES_mali.so` blobs that lack desktop BC1–BC7 texture compression and stall behind outdated Vulkan revisions.

**Parsnip bridges that gap.** It implements a clean-room `kbase_kmod` backend inside Mesa 27 PanVK, unlocks Valhall `v9` Job Manager (JM) **Vulkan 1.4.370** + `VK_EXT_robustness2` (`nullDescriptor`), fixes MediaTek Gralloc & Android SurfaceFlinger WSI, and embeds a bit-exact on-GPU **BC1–BC7** engine directly inside a single `8.1 MiB` Adrenotools HAL binary.

---

## Feature Comparison Matrix

| Capability | Stock Arm `libGLES_mali.so` | Upstream Mesa PanVK (DRM) | **Parsnip v5.0 (`r7`)** |
| :--- | :---: | :---: | :---: |
| **Runs on Stock Android `/dev/mali0`** | Yes | No (needs Linux DRM) | **Yes (Multi-SoC `mtk72`/`arm72`/`arm64` Auto-Probe)** |
| **Vulkan API Version (Mali-G57 `v9`)** | `1.1` / `1.3` (vendor-locked) | `v9` JM unsupported | **`1.4.370` + `shaderFloat16` + `CmdWriteTimestamp2`** |
| **GPU Memory Heap (8 GB Phone)** | Vendor-fixed | ~`2.5–3.0 GiB` cap | **Dynamic `5.61 GiB` (`75%` RAM, configurable)** |
| **OOM Protection (Command Pool Trim)** | Vendor-managed | Unbounded slab retention | **Yes (Auto-Trim `<= 2 slabs / 4 MiB`, `+0 KiB` delta)** |
| **D3D12 (`vkd3d-proton`) Core Stack** | Partial | CSF `v10+` only | **BDA + TimelineSem + Bindless + NonUniform + StdUBO** |
| **Android `HMI` HAL & `AHardwareBuffer`** | Yes | Partial (no MTK fix) | **Yes (MediaTek `fd[1]` + `-1` fence + Placed-Mem guard)** |
| **Smart BC1–BC3 + GPU BC1–BC7 + Blit** | No (`textureCompressionBC=0`) | No | **Yes (HW pass-through + 16 BCn + SRGB + Compute Blit)** |
| **User Config & Diagnostics** | Hidden `MALI_DFC` | Env vars only | **`/sdcard/Download/parsnip_env.txt` + `PARSNIP_LOG=1`** |
| **Runtime Dependencies (`NEEDED`)** | Proprietary vendor blobs | `libdrm.so`, `libc++_shared.so` | **100% Stock Android `/system/lib64/` only** |

---

## Developer Pitfalls (Red) vs. Parsnip v7.0 Solutions (Green)

<p align="center">
  <img src="assets/pitfalls_vs_parsnip.png" alt="Common Mali PanVK Developer Pitfalls vs Parsnip v7.0 Solutions" width="100%">
</p>

```diff
- PITFALL 1: Slash '/' in meta.json "name" breaks Bannerlator/Winlator into an unloadable "tmp" entry + vendor libui.so fails untrusted_app_27
+ PARSNIP 1: Slash-free meta.json ("Parsnip Universal v7.0 r9") + 100% stock /system/lib64/ NEEDED only (zero libui.so / libdrm.so / libc++_shared.so)

- PITFALL 2: VK_EXT_map_memory_placed fails (-5) on mali_kbase SAME_VA (Wine 32-bit black screens) & vkGetMemoryFdKHR returns ENOTSUP
+ PARSNIP 2: True /dev/dma_heap/system-uncached dma-buf backed memory — exact MAP_FIXED VA placement + native vkGetMemoryFdKHR export (silicon-verified)

- PITFALL 3: Exporting a userspace eventfd to SurfaceFlinger fails SYNC_IOC_MERGE (ENOTTY), causing display black-screen / flicker
+ PARSNIP 3: Present queue drained in vk_common_QueueSignalReleaseImageANDROID + valid -1 Android HAL fence returned

- PITFALL 4: Importing MediaTek fd[0] (anon_inode:gralloc_extra) breaks AHardwareBuffer on MTK & Android 14-16 ROMs without IMapper 4.0
+ PARSNIP 4: Cross-SoC pick_dmabuf_fd() skips gralloc_extra / memfd / ashmem / sync_file to bind true /dmabuf (fd[1])

- PITFALL 5: vkCmdCopyImage breaks BC1-BC7, inaccurate BC1-BC5 decode, and missing BCn support on Mali-G57
+ PARSNIP 5: Bit-exact built-in GPU BC1-BC7 (16 formats, 14-mode BC6H HDR, 8-mode BC7) + Compute CopyImage / BlitImage + Smart HW BC1-BC3 pass-through

- PITFALL 6: Uncapped command pools & per-CmdBuf TLS cause 3.6-5 GB OOM kills; Mesa caps 8 GB phones to ~2.5 GiB Vulkan heap
+ PARSNIP 6: Command Pool Auto-Trim (+4 KiB over 200x resets), flat 64-CmdBuf TLS (+5.2 MiB total), and dynamic sysinfo() RAM heap (5.61 GiB on 8 GB)

- PITFALL 7: Valhall v9 TEX_FETCH returns (0,0,0,0), vkCmdClearAttachments crashes Eden, and Cubemap LOAD_OP_LOAD risks face loss
+ PARSNIP 7: driver_set[0] dummy sampler fix + verified 8x PushDesc + vkCmdClearAttachments + 6/6 Cubemap LOAD_OP_LOAD preservation

- PITFALL 8: Hardcoded mtk72 atom & JM-only builds crash Samsung Exynos (64B atom) and Dimensity/Pixel CSF (v10-v14)
+ PARSNIP 8: Runtime Multi-SoC Atom Auto-Probe (mtk72/arm72/arm64) + Adaptive EXEC_VA + Universal v6-v14 JM & CSF in ONE standalone binary
```

---

## System Architecture

<p align="center">
  <img src="assets/architecture.png" alt="Parsnip v3.0 System Architecture" width="100%">
</p>

For byte-level IOCTL tables, Valhall descriptor layouts, and patch breakdown, see [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

---

## Supported ARM Mali JM GPUs

Parsnip targets Android devices running stock **`mali_kbase` v11.x (Job Manager)** with `/dev/mali0` accessible (`0666`):

| Architecture | Mesa Arch | Supported Mali GPUs | Target Android SoCs | Status |
| :--- | :---: | :--- | :--- | :---: |
| **Valhall Gen 1 (JM)** | `v9` | **Mali-G57, G68, G77, G78, G78AE** | MediaTek Helio G99 / Dimensity 700–1200 / 7050 • Samsung Exynos 990 / 1080 / 1280 / 1330 / 1380 / 2100 • **Google Tensor G1** • **Kirin 9000** • Unisoc T760/T820 | **Silicon-Verified (`G57 MC2 / MT6789`)** |
| **Bifrost Gen 2/3 (JM)** | `v7` | **Mali-G52, G76, G51, G31** | MediaTek Helio G70/G80/G85/G88/G90T/G95 • Exynos 9820/9825 • Kirin 980/990 • Unisoc T606/T612/T616 | Bundled in Universal binary |
| **Bifrost Gen 1 (JM)** | `v6` | **Mali-G72, G71** | Samsung Exynos 9611 / 9810 • MediaTek Helio P60/P70 • Kirin 970 | Bundled in Universal binary |
| **Valhall Gen 2+ / 5th Gen (CSF)** | `v10–v14` | **Mali-G610, G615, G710, G715, G720, Immortalis-G925, G1-Ultra** | Dimensity 7200 / 7300 / 8100 / 8300 / 8400 / 9300 / 9400 • **Google Tensor G2 / G3 / G4** | **Compiled & bundled (`kbase_csf` backend, awaiting CSF silicon test)** |

---

## Key Engineering Breakthroughs

1. **Reverse-Engineering `mali_kbase` v11.0 Userspace ABI (`kbase_kmod.c`):**
   Captured and validated the exact 72-byte `base_jd_atom` layout (`jc` at `+0x08`, `atom_number` at `+0x30`, `core_req` at `+0x34`), `SAME_VA | BASE_MEM_COHERENT_LOCAL` (`0x280f`) allocations, `KBASE_IOCTL_MEM_EXEC_INIT` executable VA setup, and the 24-byte `KBASE_IOCTL_MEM_IMPORT` (`0xc0188016`) `dma-buf` import ABI.
2. **True Async Job Pipelining (`r4`):**
   Replaced synchronous submit blocking with a per-context background event reader `pthread` (`poll` + 24-byte `base_jd_event_v2` `read`), 255 in-flight atom slots, and process-global sequence syncobjs so `DRM_IOCTL_PANFROST_SUBMIT` returns immediately without stalling CPU command recording.
3. **Unlocking Valhall `v9` JM Vulkan 1.4.370 & `nullDescriptor` (`r5`):**
   Solved the `v9` `TEX_FETCH` dummy sampler bug in `driver_set[0]`, implemented GPU-driven `panlib_v9_draw_indirect` / `draw_indexed_indirect` OpenCL precomp kernels, wired Valhall vertex attribute descriptors, and unlocked **Vulkan 1.4.370** + **`VK_EXT_robustness2` (`nullDescriptor`)** on `PAN_ARCH >= 9` (while honestly gating `VK_EXT_sampler_filter_minmax` to `v10+` after silicon testing confirmed `v9` ignores sampler reduction bits).
4. **SurfaceFlinger `-1` Fence Fix & MediaTek Gralloc Fix:**
   Fixed Android display black-screens/flicker by draining the present queue in `vk_common_QueueSignalReleaseImageANDROID` and returning `*pNativeFenceFd = -1` (instead of an `eventfd` rejected by `SYNC_IOC_MERGE` with `ENOTTY`), and patched `u_gralloc` / `pick_dmabuf_fd()` to skip MediaTek's `fd[0]` (`anon_inode:gralloc_extra`) and import `fd[1]` (`/dmabuf`).
5. **Zero-Layer Built-In GPU BC1–BC7 + Compute `CopyImage`/`BlitImage` (`panvk_bcn_builtin.c`):**
   Hooked directly inside `vk_android_hal_open` to decode all 16 BCn formats (BC1–BC5, 14-mode BC6H HDR, 8-mode BC7, SRGB mutable views, mipmaps with Mip Priority) plus compute-backed `vkCmdCopyImage` and `vkCmdBlitImage` (`NEAREST` & `LINEAR`), `VK_EXT_multi_draw`, and `PARSNIP_SPOOF`.
6. **Zero-Dependency Standalone Android HAL Linking (`kbase_standalone_shims.c`):**
   Eliminated `libdrm.so`, `libc++_shared.so`, `libzstd.so`, and all Termux `RPATH` entries so `vulkan.panvk_kbase.so` loads cleanly inside any unprivileged `untrusted_app_27` process.

---

## Verified Hardware Benchmarks & Test Matrix

All tests executed **unprivileged** (`uid=10358`, `env -i PATH=/system/bin:/vendor/bin`, **no `su`**, **no `LD_LIBRARY_PATH`**) on **MediaTek MT6789 (Helio G99) / ARM Mali-G57 MC2 (`0x9093`, `mali_kbase 11.0`)**:

| Verification Suite | Scope | Result | Measured Output |
| :--- | :--- | :---: | :--- |
| **`test_panvk_r7_universal`** | Dynamic RAM Heap, `parsnip_env.txt`, `PARSNIP_LOG=1`, D3D12 Audit | **PASS** | `5.61 GiB` (`75%`) / `3.74 GiB` (`50%`) • `AtomLayout: mtk72` |
| **`test_panvk_r6_gameready`** | HUD, UUID, FP16, `CmdWriteTimestamp2`, RTT Coherency, 200× OOM Trim | **PASS** | `TS2 delta=55000 ns` • RTT `512/3584/0` • **200× OOM `+0 KiB`** |
| **`test_panvk_r5_vk14`** | `apiVersion`, `VK_EXT_robustness2`, `nullDescriptor` GPU read | **PASS** | `API 1.4.370` • `ssbo=0 tex=(0.0,0.0,0.0)` • `0` faults |
| **`test_panvk_r3_allinone`** | Smart Native BC1–BC3 + GPU BC1, BC3, BC5, BC6H HDR, BC7 (M6 & M7) | **PASS** | `failures=0` (bit-exact across all formats) |
| **`test_panvk_r4_features`** | `PARSNIP_SPOOF=amd`, BCn `CopyImage`, BCn `BlitImage` | **PASS** | `0x1002:0x73df` • Copy `(255,0,0,255)` • Blit `(0,0,255,255)` |
| **`test_panvk_r2_stress` (Async)** | Pipelined non-blocking submit + background event reader, 100-frame AHB | **PASS** | **`2,167.0 FPS`** (`0.461 ms/f`) • `VmRSS +4 KiB` • `0` faults |
| **`test_panvk_r2_stress` (Sync)** | `DrawIndirect`, `DrawIndexedIndirect`, `DispatchIndirect`, 100-frame AHB | **PASS** | `1,756.7 FPS` (peak `4,020.4 FPS`) • **`VmRSS +0 KiB`** • `4096/4096` |
| **ELF `readelf -d` Audit** | `NEEDED`, `SONAME`, `RPATH`/`RUNPATH` | **PASS** | `8.1 MiB` stripped • **8 stock Android libs only** • empty `RPATH` |

### D3D12 (`vkd3d-proton`) & Emulator Feature Readiness (`v9` JM)

| Feature / Extension | Status | Notes |
| :--- | :---: | :--- |
| `bufferDeviceAddress` / `timelineSemaphore` | **YES** | Native on Valhall `v9` JM |
| `runtimeDescriptorArray` / `shaderSampledImageArrayNonUniformIndexing` | **YES** | Bindless textures enabled |
| `descriptorBindingPartiallyBound` / `UpdateUnusedWhilePending` | **YES** | Native `PAN_ARCH >= 9` |
| `imagelessFramebuffer` / `separateDepthStencilLayouts` / `uniformBufferStandardLayout` | **YES** | Native on `v9` JM |
| `VK_KHR_multiview` / `shaderFloat16` / `shaderInt16` / `VK_EXT_map_memory_placed` | **YES** | Verified on Mali-G57 |
| `VK_EXT_robustness2` (`nullDescriptor`) / `CmdWriteTimestamp2` | **YES** | Hardware verified (`0` faults) |
| `drawIndirectCount` / `geometryShader` / `samplerFilterMinmax` | **NO (Honest Gate)** | CSF `v10+` HW/queue-only in upstream Mesa 27 |
| `shaderClipDistance` / `shaderCullDistance` / `multiViewport` / `fillModeNonSolid` | **NO (Upstream)** | Not yet implemented in upstream PanVK |

---

## Multi-Emulator Downloads & Configuration

| Package | Target Emulators / Environments | Format |
| :--- | :--- | :--- |
| **[`Parsnip_Universal_r9.zip`](release/Parsnip_Universal_r9.zip)** | **Winlator, Bannerlator, GameNative, Eden, Dolphin, PPSSPP, Switch emulators** | Adrenotools (`vulkan.panvk_kbase.so`, slash-free `meta.json`) |
| **[`Parsnip_Universal_r9_ARMSX2.zip`](release/Parsnip_Universal_r9_ARMSX2.zip)** | **ARMSX2** | Adrenotools (`libvulkan_freedreno.so`, slash-free `meta.json`) |
| **[`parsnip_icd.json`](release/parsnip_icd.json)** | **Termux / Linux Vulkan Loader** (`VK_ICD_FILENAMES`) | Khronos ICD JSON |
| **[`libVkLayer_mali_compat.so`](release/libVkLayer_mali_compat.so)** | **Stock Arm `libGLES_mali.so` users** (standalone BC1–BC7 layer) | Vulkan Explicit Layer |

### Zero-Edit User Config (`/sdcard/Download/parsnip_env.txt`)
Create `/sdcard/Download/parsnip_env.txt` on your phone to tune Parsnip without touching emulator settings (explicit emulator env vars still take priority):

```ini
# /sdcard/Download/parsnip_env.txt
heap_memory_percent=0.75   # GPU heap % of total RAM (0.30..0.90)
spoof=amd                  # Optional: amd | nvidia | adreno
bcn=1                      # Built-in GPU BC1-BC7 engine (1=on, 0=off)
sync=0                     # 0=async pipelining, 1=sync submit
log=1                      # Write session & fault diagnostics to /sdcard/Download/parsnip_log.txt
```

### 2. Standalone Vulkan Layer (for Stock Arm `libGLES_mali.so`)
If you want GPU BC1–BC7 decompression + `VK_EXT_multi_draw` on top of the stock proprietary Mali driver, use [`release/libVkLayer_mali_compat.so`](release/libVkLayer_mali_compat.so) + [`release/VkLayer_mali_compat.json`](release/VkLayer_mali_compat.json) alongside [`release/mali_dfc_best.config`](release/mali_dfc_best.config).

### 3. Environment Variables

| Variable | Default | Description |
| :--- | :---: | :--- |
| `PANVK_BCN` | `1` | Enable (`1`) or disable (`0`) built-in GPU BC1–BC7 decompression, `CopyImage`/`BlitImage`, and `VK_EXT_multi_draw`. |
| `PARSNIP_HEAP_PERCENT` | `0.75` | Fraction of total phone RAM exposed as `DEVICE_LOCAL` Vulkan heap (`0.30`–`0.90`, alias `heap_memory_percent`). |
| `PARSNIP_ATOM_LAYOUT` | `auto` | Multi-SoC `base_jd_atom` ABI selection (`auto` probes `mtk72` → `arm72` → `arm64`, alias `atom_layout`). |
| `PARSNIP_LOG` | `0` | Write session diagnostics & any kbase GPU faults to `/sdcard/Download/parsnip_log.txt` (`1` = on, alias `log`). |
| `PARSNIP_BC_FORCE_EMU` | `0` | Force GPU compute BC1–BC3 emulation even on hardware reporting native `textureCompressionBC` (`1` = force emulate). |
| `PARSNIP_BC_MIP_PRIORITY` | `1` | Process multi-region `vkCmdCopyBufferToImage` uploads from highest `mipLevel` downward (`1` = on, `0` = off). |
| `PARSNIP_SPOOF` | *(unset)* | Spoof GPU identity for games that blacklist Mali: `amd` (RX 6700 XT), `nvidia` (RTX 3070), or `adreno` (Adreno 740). |
| `PARSNIP_SYNC_SUBMIT` | `0` | Force synchronous `poll+read` inside `DRM_IOCTL_PANFROST_SUBMIT` (`1`) for debugging or ultra-low-latency micro-benches. |
| `PANVK_NOAFBC` | `0` | Force linear layout / disable AFBC (`1`) to diagnose texture tiling artifacts. |
| `PANVK_USE_KBASE` | `1` | Prefer `/dev/mali0` `kbase_kmod` backend over Linux DRM discovery. |

---

## Reproducible Build

```bash
# 1. Clone Mesa 27.0.0-devel and apply the unified Parsnip r5 patch
git clone --depth 1 https://gitlab.freedesktop.org/mesa/mesa.git
cd mesa && git apply ../patches/mesa_panvk_kbase_universal_r9.patch

# 2. Build universal v6/v7/v9 Android HAL + link standalone zero-dep binary
bash ../patches/build_panvk_android.sh
```

---

## Repository Layout

```text
Parsnip/
├── assets/         # 2x Retina PNG hero banner & system architecture diagram
├── baremetal/      # Standalone /dev/mali0 kbase v11.0 hardware tools (zero Vulkan/Mali blobs)
├── docs/           # Byte-level architecture, IOCTL ABI, and descriptor documentation
├── layer/          # Standalone Vulkan explicit layer + GLSL 450 BC1–BC7 & blit shaders
├── patches/        # Unified Mesa 27 r5 patch, kbase_standalone_shims.c, panvk_bcn_builtin.c
├── release/        # Parsnip_Universal_r5.zip, libVkLayer_mali_compat.so, SHA256SUMS.txt
└── tests/          # Unprivileged hardware verification & 100-frame AHB stress suites
```

---

## Credits & Upstream Attribution

Parsnip stands on the shoulders of the open-source graphics community. Deep thanks to:
- **Mesa 3D** contributors for the Vulkan runtime, NIR compiler infrastructure, and `vk_android` WSI layer.
- **Panfrost & PanVK** developers and **Collabora** engineers for reverse-engineering Bifrost and Valhall ISAs, descriptors, and building upstream PanVK.

---

## License, Copyright & Legal Notice

- **Copyright © 2026 Ammar Ashraf (`playboiammav`).** All original code, patches, shaders, shims, tooling, and documentation in this repository are licensed under the **[MIT License](LICENSE)** (`SPDX-License-Identifier: MIT`).
- **Clean-Room Open-Source Declaration:** Parsnip contains zero proprietary Arm, MediaTek, or vendor binaries. All `mali_kbase` v11.0 interactions were derived from public Linux kernel interfaces and clean-room interoperability research.
- **Trademark Disclaimer:** ARM, Mali, Bifrost, and Valhall are registered trademarks of Arm Limited. Vulkan is a registered trademark of the Khronos Group Inc. Android is a trademark of Google LLC. MediaTek is a trademark of MediaTek Inc. This project is independent and not affiliated with or endorsed by any of these organizations.
