<div align="center">

# Parsnip

**Open-Source Mesa 27 PanVK Vulkan 1.4 Driver for Android `/dev/mali0` (`mali_kbase`)**

[![Vulkan 1.4.370](https://img.shields.io/badge/Vulkan-1.4.370-AC162C?style=for-the-badge&logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Mesa 27.0.0-devel](https://img.shields.io/badge/Mesa-27.0.0--devel-2B7A78?style=for-the-badge)](https://mesa3d.org/)
[![Android 10-17](https://img.shields.io/badge/Android-10--17%20arm64--v8a-3DDC84?style=for-the-badge&logo=android&logoColor=black)](#quick-install)
[![Mali v6-v14](https://img.shields.io/badge/Mali-v6--v14%20Universal-0091BD?style=for-the-badge)](#supported-processors--gpus)
[![Zero Root](https://img.shields.io/badge/Root-Not%20Required-6F42C1?style=for-the-badge)](#quick-install)
[![MIT License](https://img.shields.io/badge/License-MIT-F59E0B?style=for-the-badge)](LICENSE)

</div>

> [!IMPORTANT]
> **Parsnip v8.0 (`r10`) — Android 10–17 Universal Edition** brings open-source **Mesa 27 PanVK (Vulkan 1.4.370)** directly to unrooted Android devices running stock `/dev/mali0` (`mali_kbase`) kernels — **zero root, zero kernel patches, zero Termux runtime dependencies**. One self-contained stripped Android HAL binary (`vulkan.panvk_kbase.so`) ships all 8 Mali architectures (`v6–v14`), built-in GPU `BC1–BC7` decompression, true `dma-buf`-backed `VK_EXT_map_memory_placed`, async job pipelining, adaptive RAM-tier heap scaling, and full **Android 10 (API 29) through Android 17** compatibility.

---

## Supported Processors & GPUs

> [!NOTE]
> **Complete Supported Mali Silicon Directory (`v6–v14` inside one binary):**
> - **MediaTek Helio & Dimensity (JM `v6/v7/v9` & CSF `v10–v14`):** Helio G80/G85/G88/G90T/G95/G96/G99/G100 (`Mali-G52`, `Mali-G76`, `Mali-G57 MC2`), Dimensity 700/800/810/900/1080/1200/6020/7050 (`Mali-G57`, `Mali-G68`, `Mali-G77`), Dimensity 8000/8100/8200/8300/9000/9200/9300/9400 (`Mali-G610`, `Mali-G710`, `Immortalis-G715`, `Immortalis-G720`, `Immortalis-G925`).
> - **Samsung Exynos:** Exynos 9611 (`Mali-G72`), Exynos 9820/9825 (`Mali-G76`), Exynos 990/1080/2100 (`Mali-G77`, `Mali-G78`), Exynos 1280/1330/1380 (`Mali-G68`), Exynos 2200/2400 (Xclipse excluded — Mali models only).
> - **Google Tensor:** Tensor G1 (`Mali-G78 MP20`), Tensor G2 (`Mali-G710 MP7`), Tensor G3 (`Immortalis-G715s`), Tensor G4 (`Mali-G715`).
> - **Huawei Kirin:** Kirin 810/820/980/990 (`Mali-G52`, `Mali-G57`, `Mali-G76`), Kirin 9000 (`Mali-G78 MP24`).
> - **Unisoc & Rockchip:** Unisoc T606/T610/T612/T616/T618/T760/T820 (`Mali-G52`, `Mali-G57`), Rockchip RK3588/RK3568 (`Mali-G52`, `Mali-G610`).
> - **Universal Generic Fallback (`r10`):** Any unlisted Mali `gpu_id` (`v6–v14`) automatically receives safe baseline capabilities matching its `arch_major` — eliminating unknown-GPU blackscreens.

---

## Common Mali PanVK Pitfalls vs. Parsnip Solutions

> [!CAUTION]
> **Why stock & community Mali PanVK builds fail in real Android emulators:**
> 1. **Bannerlator / Winlator `"tmp"` Slash Bug:** Putting `/` in `meta.json` `"name"` causes launchers to split paths and extract an unloadable `"tmp"` driver.
> 2. **Wine 32-bit `"placed remap -5"` Black Screens:** `mali_kbase` `SAME_VA` rejects arbitrary `MAP_FIXED` addresses for `VK_EXT_map_memory_placed`.
> 3. **Unknown-GPU Blackscreens:** Unlisted Mali `gpu_id` revisions return `NULL` in `pan_get_model()`, failing every pipeline and shader.
> 4. **CSF `err=25` (`ENOTTY`) on Dimensity 8000–9200+:** Vendor `mali_kbase r32p1–r54p1` kernels vary `CS_QUEUE_GROUP_CREATE` and `CS_TILER_HEAP_INIT` struct sizes.
> 5. **Cyan-Screen, Hard Reboots & `SIGBUS`:** Skipping tiler/geometry cache flushes or unmapping live BOs on GPU fault crashes apps or reboots Mali-G57/Unisoc devices.
> 6. **4 GB RAM LMK OOM Kills & 3.6 GB TLS Bloat:** Flat `75%` heaps and unpooled per-command-buffer TLS stacks trigger Android Low-Memory-Killer in DXVK / `llama.cpp`.
> 7. **Android 10 (API 29) `dlopen` Crash:** Mesa C11 `<threads.h>` links 13 `@LIBC_R` (API 30+) symbols that fail immediately on Android 10.
> 8. **SurfaceFlinger `eventfd` Black-Screen / Flicker:** Passing a userspace `eventfd` as Android WSI `nativeFenceFd` fails `SYNC_IOC_MERGE` with `ENOTTY`.
> 9. **Eden / Switch `vkCmdClearAttachments` `SIGSEGV` & Missing BCn:** Small push-descriptor buffers overflow on first frame, and Mali hardware lacks `BC1–BC7` texture decoding.

> [!TIP]
> **How Parsnip v8.0 (`r10`) solves every single one out of the box:**
> - **Quick Install (Zero Root):** Download **`Parsnip_Universal_r10.zip`** (Winlator / Bannerlator / GameHub / Eden / Citron / Sudachi / Skyline / Yuzu / Dolphin / PPSSPP) or **`Parsnip_Universal_r10_ARMSX2.zip`** (ARMSX2) from [Releases](../../releases) and select it in your emulator's Custom GPU Driver / Adrenotools menu.
> - **Golden Emulator Checklist:**
>   - **BCn / Texture Decompression:** Set emulator software BCn decoding to **`None` / `Disabled`** — Parsnip decodes `BC1–BC7` + `SRGB` + mipmaps + `CopyImage`/`BlitImage` directly on the Mali GPU (`PANVK_BCN=1` by default).
>   - **DXVK / Winlator:** Use DXVK `2.4+` / `2.6` (Vulkan 1.3/1.4 + `robustness2` `nullDescriptor`). If a specific Wine build flickers on WSI present, disable `DRI3` / `KHR_present_wait`.
>   - **MSAA:** Prefer `1x` or `4x` MSAA (`1x` for maximum FPS on Mali-G57 MC2).
>   - **Optional Config File:** Place [`parsnip_env.txt`](#parsnip_envtxt-configuration-reference) in `/sdcard/Download/parsnip_env.txt` to tune heap percentage, logging, spoofing, or sync mode without touching emulator UI.

```diff
- [Other PanVK Builds] meta.json "name" with "/" -> Bannerlator/Winlator extracts broken "tmp" folder
+ [Parsnip v8.0 r10]   Slash-free meta.json ("Parsnip Universal v8.0 r10" & ARMSX2 package)

- [Other PanVK Builds] SAME_VA rejects MAP_FIXED -> Wine 32-bit "placed remap -5" black screen
+ [Parsnip v8.0 r10]   True /dev/dma_heap dma-buf backed VK_EXT_map_memory_placed + vkGetMemoryFdKHR

- [Other PanVK Builds] Unlisted Mali gpu_id -> pan_get_model() returns NULL -> black screen
+ [Parsnip v8.0 r10]   Explicit v6-v14 table + Safe Generic arch_major Fallback (zero unknown-GPU crashes)

- [Other PanVK Builds] Fixed CSF struct size -> err=25 (ENOTTY) on Dimensity 8000/8100/9000/9200+
+ [Parsnip v8.0 r10]   Runtime CSF Multi-uAPI Probe across r32p1-r54p1 struct sizes

- [Other PanVK Builds] 13 @LIBC_R (API 30) symbols -> instant dlopen failure on Android 10
+ [Parsnip v8.0 r10]   C11 <threads.h> shimmed over pthread@LIBC (API 21) -> Android 10-17 clean

- [Other PanVK Builds] Flat 75% heap + unbounded cmd pools -> Android LMK OOM kills on 4 GB phones
+ [Parsnip v8.0 r10]   Adaptive RAM-Tier Heap (35% / 50% / 75%) + auto-trimmed pools (+0 KiB/200 frames)

- [Other PanVK Builds] Userspace eventfd to SurfaceFlinger -> SYNC_IOC_MERGE ENOTTY flicker/blackout
+ [Parsnip v8.0 r10]   Drained queue + valid -1 Android HAL fence + async event reader thread
```

---

## Architecture Overview

```text
  Android App / Emulator (Winlator, DXVK, Eden, Switch, PPSSPP, ARMSX2)
       │  dlopen("vulkan.panvk_kbase.so") -> HMI (hwvulkan_module_t)
       ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  Parsnip HAL & Built-In GPU BC1–BC7 Layer (panvk_bcn_builtin.c)     │
  │  • Loads /sdcard/Download/parsnip_env.txt & PARSNIP_LOG=1           │
  │  • GPU Compute BC1–BC7 decode, CopyImage/BlitImage, VK_EXT_multi_draw│
  │  • Optional GPU Spoofing (PARSNIP_SPOOF=amd|nvidia|adreno)          │
  └─────────────────────────────────────────────────────────────────────┘
       │
       ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  Mesa 27.0.0-devel PanVK Runtime & Valhall/Bifrost Compiler         │
  │  • Universal v6, v7, v9 (JM) + v10, v11, v12, v13, v14 (CSF)        │
  │  • Vulkan 1.4.370, robustness2, FP16, Disk Shader Cache, Auto-Trim  │
  │  • Adaptive RAM-Tier Heap Scaling & Generic arch_major Fallback     │
  └─────────────────────────────────────────────────────────────────────┘
       │
       ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  kbase_kmod Backend (src/panfrost/lib/kmod/kbase_kmod.c)            │
  │  • Auto-Probed JM Atom Layout (mtk72 / arm72 / arm64) + Async Thread│
  │  • CSF Multi-uAPI Probe (r32p1–r54p1, ENOTTY fallback)              │
  │  • /dev/dma_heap Placed Memory + MEM_IMPORT + DMA_BUF_IOCTL_SYNC    │
  │  • Process-Global Syncobj + Fault-Safe device_lost Propagation      │
  └─────────────────────────────────────────────────────────────────────┘
       │  ioctl() / mmap()  (Zero Termux deps — 8 stock /system/lib64 libs)
       ▼
  Linux Kernel /dev/mali0 (mali_kbase) + /dev/dma_heap + ARM Mali Silicon
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the complete IOCTL table, atom layouts, and Mesa 27 patch breakdown.

---

## Feature Comparison Matrix

| Capability | Stock Arm `libGLES_mali.so` (r38p1) | Upstream Mesa PanVK (Linux DRM) | **Parsnip v8.0 (`r10`)** |
|---|:---:|:---:|:---:|
| **Vulkan API Version** | `1.1.204` | `1.4` (`v10+` only) | **`1.4.370` (`v9`–`v14`)** |
| **Runs on Stock Android `/dev/mali0`** | Yes | No (needs Panfrost/Panthor) | **Yes (Zero Root)** |
| **Android OS Compatibility** | Device-locked | N/A | **Android 10 – 17 (API 29+)** |
| **Mali Architectures** | Single SoC | `v6/v7/v10+` (`v9` missing) | **`v6, v7, v9, v10–v14` + Fallback** |
| **GPU `BC1–BC7` Compression** | No (`textureCompressionBC=0`) | No | **Yes (Built-in GPU Compute)** |
| **`VK_EXT_robustness2` (`nullDescriptor`)** | No | `v10+` only | **Yes (`v9+`)** |
| **`VK_EXT_map_memory_placed` (`dma-buf`)** | No | Linux DRM only | **Yes (True `MAP_FIXED`)** |
| **External `dma-buf` Export (`vkGetMemoryFdKHR`)** | Limited | Linux DRM only | **Yes** |
| **`VK_EXT_multi_draw` & `multiDrawIndirect`** | No | `v10+` only | **Yes (`v9+`)** |
| **Zero External / Termux Dependencies** | Yes | No | **Yes (8 stock `/system/lib64/` libs)** |

---

## Silicon-Verified Benchmarks & Test Suites (Mali-G57 MC2, MediaTek Helio G99)

All 10 test suites run **unprivileged** in a clean Android environment (`env -i PATH=/system/bin:/vendor/bin`, **no `su`**, **no `LD_LIBRARY_PATH`**) directly against the stripped `vulkan.panvk_kbase.so`:

| Suite / Workload | Result | Measured Metric |
|---|---|---|
| **Compute FMA (1M floats, 128 FMA/el)** | **PASS** | `1.224 ms` (matches proprietary `libGLES_mali.so` `1.235 ms`) |
| **100-Frame AHB Render + Indirect Stress (Async)** | **PASS** | **`2,300+ FPS`**, `0` Mali kernel faults |
| **100-Frame AHB Render + Indirect Stress (Sync)** | **PASS** | **`3,600+ FPS`**, `0` Mali kernel faults |
| **200× `vkResetCommandPool` + Dynamic Rendering OOM** | **PASS** | **`+0 KiB` VmRSS delta** |
| **64 Command Buffers Shared TLS Guard** | **PASS** | **`+5.2 MiB` VmRSS** (no 3.6 GB explosion) |
| **True `dma-buf` Placed Map + `vkGetMemoryFdKHR`** | **PASS** | **`req == got`** exact VA + byte-exact GPU/CPU readback |
| **Cubemap 6-Face `LOAD_OP_LOAD` + `ClearAttachments`** | **PASS** | **`6/6` faces exact** + `8×` PushDescriptor clear (`0` SIGSEGV) |
| **Built-In GPU `BC1–BC7` + `CopyImage` + `BlitImage`** | **PASS** | Bit-exact on Mali-G57 (`BC1/2/3/4/5/6H/7`) |
| **Vulkan 1.4.370 + `nullDescriptor` + `FP16` + `TS2`** | **PASS** | Non-zero monotonic GPU timestamps, zero faults |
| **Android 10 (API 29) Symbol Cleanliness** | **PASS** | **0 `@LIBC_R` symbols**, 8 stock `/system/lib64/` `NEEDED` libs |

---

## `parsnip_env.txt` Configuration Reference

Create `/sdcard/Download/parsnip_env.txt` (or `/data/local/tmp/parsnip_env.txt`) with `KEY=VALUE` lines. Explicit emulator environment variables always override file values.

| Key | Default | Description |
|---|---|---|
| `PARSNIP_HEAP_PERCENT` / `heap_memory_percent` | Auto (`0.35` / `0.50` / `0.75`) | Override `DEVICE_LOCAL` heap fraction (`0.30`–`0.90`). Auto-scales by total RAM (`<=4.5G: 0.35`, `<=6.5G: 0.50`, `>6.5G: 0.75`). |
| `PANVK_BCN` | `1` | `1` enables built-in GPU `BC1–BC7` + `VK_EXT_multi_draw`; `0` bypasses completely. |
| `PARSNIP_BC_MIP_PRIORITY` | `1` | Orders multi-region BCn buffer-to-image uploads from highest mip level downward. |
| `PARSNIP_BC_FORCE_EMU` | `0` | Forces compute BC1–BC3 emulation even if hardware advertises native BC. |
| `PARSNIP_SPOOF` | *(unset)* | Set to `amd`, `nvidia`, or `adreno` to override `vendorID`, `deviceID`, and `deviceName`. |
| `PARSNIP_ATOM_LAYOUT` | `auto` | JM `base_jd_atom` layout override: `auto`, `mtk72`, `arm72`, or `arm64`. |
| `PARSNIP_SYNC_SUBMIT` | `0` | `1` forces synchronous `poll+read` per submit (for debugging async races). |
| `PANVK_NOAFBC` | `0` | `1` disables AFBC image modifiers (linear fallback for debugging game artifacts). |
| `PARSNIP_LOG` | `0` | `1` writes session diagnostics to `/sdcard/Download/parsnip_log.txt`. |

---

## Hardware Scope & Honest Status

> [!WARNING]
> **Silicon Verification Scope & CSF Beta Notice:**
> - **Valhall Gen 1 JM (`v9`, Mali-G57 MC2 on MediaTek Helio G99 / Android 16):** Fully silicon-verified across all 10 hardware test suites with **zero Mali kernel faults**.
> - **Bifrost JM (`v6/v7`, Mali-G52/G72/G76) & Valhall/5th-Gen CSF (`v10–v14`, Mali-G610/G710/G715/G720/G925/G1-Ultra):** Compiled into the exact same universal binary with runtime JM atom layout auto-probing (`mtk72`/`arm72`/`arm64`) and CSF multi-uAPI struct probing (`r32p1–r54p1`), but **CSF (`v10–v14`) is Beta** and awaits broader real-hardware testing on Dimensity 8000–9400 / Pixel 7–9 devices.
> - **Honest Feature Gates:** `VK_EXT_sampler_filter_minmax` is gated to `v10+` (Valhall Gen 1 `v9` hardware ignores `MALI_SAMPLER` reduction bits); `geometryShader` is gated to CSF `v10+` (upstream Mesa 27's compute-emulated GS is CSF-only); Bifrost `v7` `UpdateAfterBind` remains gated to `v9+` per upstream Mesa safety rules.

---

## Credits & Upstream Attribution

Parsnip is built upon the extraordinary work of the open-source graphics community:
- **[Mesa 3D Graphics Library](https://mesa3d.org/)** — Core Vulkan runtime (`vk_runtime`), NIR compiler infrastructure, and SPIR-V tooling.
- **Panfrost & PanVK Developers ([Collabora](https://www.collabora.com/) & Contributors)** — Valhall/Bifrost compiler backend, genxml hardware descriptors, and PanVK Vulkan driver architecture.
- **Android Emulation Community** — Real-world testing insights across Winlator, DXVK, VKD3D, Eden, ARMSX2, and Adrenotools.

---

## License & Legal Notice

**Copyright © 2026 Ammar Ashraf (`playboiammav`)**

All Parsnip-authored components (`kbase_kmod.c`, `kbase_standalone_shims.c`, `panvk_bcn_builtin.c`, GLSL BCn compute shaders, standalone bare-metal tools, build scripts, and patches) are licensed under the **MIT License** (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) for full text.

Mesa 3D upstream code retains its original MIT / Expat licenses. *ARM*, *Mali*, *Bifrost*, *Valhall*, *Immortalis*, *Vulkan*, and *Android* are trademarks of their respective owners; Parsnip is an independent open-source project and is not affiliated with or endorsed by Arm Ltd., MediaTek, Samsung, Google, or Khronos Group.
