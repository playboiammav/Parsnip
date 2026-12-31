<div align="center">

# Parsnip

**All-Purpose Open-Source Mesa 27 PanVK Vulkan 1.4 Engine for Android `/dev/mali0` (`mali_kbase`)**

[![Vulkan 1.4.370](https://img.shields.io/badge/Vulkan-1.4.370-AC162C?style=for-the-badge&logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Mesa 27.0.0-devel](https://img.shields.io/badge/Mesa-27.0.0--devel-2B7A78?style=for-the-badge)](https://mesa3d.org/)
[![Android 10-17](https://img.shields.io/badge/Android-10--17%20arm64--v8a-3DDC84?style=for-the-badge&logo=android&logoColor=black)](#quick-install)
[![Mali v6-v14](https://img.shields.io/badge/Mali-v6--v14%20Universal-0091BD?style=for-the-badge)](#supported-processors--gpus)
[![Dual-Mode HMI+ICD](https://img.shields.io/badge/Dual--Mode-HMI%20%2B%20Khronos%20ICD-6F42C1?style=for-the-badge)](#beyond-emulators-local-ai-termux-linuxzink-media--game-engines)
[![MIT License](https://img.shields.io/badge/License-MIT-F59E0B?style=for-the-badge)](LICENSE)

</div>

> [!IMPORTANT]
> **Parsnip v9.0 (`r11`) — All-Purpose Universal Mali Vulkan 1.4 Engine** brings open-source **Mesa 27 PanVK (Vulkan 1.4.370, 141 extensions)** directly to unrooted Android 10–17 devices running stock `/dev/mali0` (`mali_kbase`) kernels — **zero root, zero kernel patches, zero Termux runtime dependencies**. One single **Dual-Mode** binary (`vulkan.panvk_kbase.so`) exports BOTH Android **`HMI` HAL** (for Adrenotools emulators) AND standard **Khronos Vulkan ICD v7** (`VK_ICD_FILENAMES=parsnip_icd.json`) — powering **Emulators**, **Local AI (`llama.cpp` / `ncnn` / `Whisper`)**, **Termux Linux Desktop (`Zink` OpenGL 4.6 / `Termux:X11`)**, **Media (`mpv` / `libplacebo` / `FFmpeg`)**, and **Native Game Engines (`Godot 4` / `Unity`)** out of the box.

---

## Supported Processors & GPUs

> [!NOTE]
> **Complete Supported Mali Silicon Directory (`v6–v14` inside one binary):**
> - **MediaTek Helio & Dimensity (JM `v6/v7/v9` & CSF `v10–v14`):** Helio G80/G85/G88/G90T/G95/G96/G99/G100 (`Mali-G52`, `Mali-G76`, `Mali-G57 MC2`), Dimensity 700/800/810/900/1080/1200/6020/7050 (`Mali-G57`, `Mali-G68`, `Mali-G77`), Dimensity 8000/8100/8200/8300/9000/9200/9300/9400 (`Mali-G610`, `Mali-G710`, `Immortalis-G715`, `Immortalis-G720`, `Immortalis-G925`).
> - **Samsung Exynos:** Exynos 9611 (`Mali-G72`), Exynos 9820/9825 (`Mali-G76`), Exynos 990/1080/2100 (`Mali-G77`, `Mali-G78`), Exynos 1280/1330/1380 (`Mali-G68`). *(Mali models only; Xclipse excluded.)*
> - **Google Tensor:** Tensor G1 (`Mali-G78 MP20`), Tensor G2 (`Mali-G710 MP7`), Tensor G3 (`Immortalis-G715s`), Tensor G4 (`Mali-G715`).
> - **Huawei Kirin:** Kirin 810/820/980/990 (`Mali-G52`, `Mali-G57`, `Mali-G76`), Kirin 9000 (`Mali-G78 MP24`).
> - **Unisoc & Rockchip:** Unisoc T606/T610/T612/T616/T618/T760/T820 (`Mali-G52`, `Mali-G57`), Rockchip RK3588/RK3568 (`Mali-G52`, `Mali-G610`).
> - **Universal Generic Fallback:** Any unlisted Mali `gpu_id` (`v6–v14`) automatically receives safe baseline capabilities matching its `arch_major` — eliminating unknown-GPU blackscreens.

---

## Real-World Pitfalls vs. Parsnip v9.0 Solutions

> [!CAUTION]
> **Why stock & community Mali drivers fail across Emulators, Local AI, Media & Game Engines:**
> 1. **HAL-Only Android Drivers Can't Run in Termux / Linux:** Exporting only `HMI` locks out `llama.cpp`, `mpv`, `FFmpeg libplacebo`, `Zink`, `ncnn`, and `vulkaninfo`.
> 2. **Fake Static `VK_EXT_memory_budget` Causes LMK OOM Kills:** `llama.cpp`, `Godot 4`, `Unity`, and `DXVK` allocate blindly into Android's OS headroom and get killed by LMK.
> 3. **`VK_KHR_cooperative_matrix` Trap on Mali (`llama.cpp` #30006):** Enabling cooperative matrix on Mali's 32 KB shared memory causes a **2.4× LLM prefill slowdown**.
> 4. **Bannerlator / Winlator `"tmp"` Slash Bug & Wine `"placed remap -5"`:** `/` in `meta.json` breaks extraction; `SAME_VA` rejects arbitrary `MAP_FIXED` addresses.
> 5. **Unknown-GPU Blackscreens & CSF `err=25` (`ENOTTY`):** Unlisted Mali `gpu_id` revisions return `NULL`; Dimensity 8000–9200+ `r32p1–r54p1` kernels vary CSF struct sizes.
> 6. **Godot 4 Cold-Start Stalls & `#119626` Mass-Teardown Crashes:** Missing Android disk cache fallback stalls startup 33–37s; mass object destruction leaks or crashes drivers.
> 7. **Android 10 (API 29) `@LIBC_R` `dlopen` Crash:** Mesa C11 `<threads.h>` pulls 13 API-30+ symbols that fail immediately on Android 10.
> 8. **SurfaceFlinger `eventfd` Blackout & Missing GPU `BC1–BC7`:** Passing userspace `eventfd` fails `SYNC_IOC_MERGE` (`ENOTTY`); Mali lacks native `BC1–BC7`.

> [!TIP]
> **Quick Install — One Engine Across Every Android Ecosystem:**
> - **Adrenotools Emulators** (Winlator, Bannerlator, GameHub, GameNative, Eden, Citron, Sudachi, Yuzu, Dolphin, PPSSPP): Install **`Parsnip_Universal_r11.zip`** from [Releases](../../releases). Set emulator software BCn decoding to **`None` / `Disabled`** (`PANVK_BCN=1` decodes `BC1–BC7` + `CopyImage`/`BlitImage` on GPU).
> - **ARMSX2:** Install **`Parsnip_Universal_r11_ARMSX2.zip`** (`libvulkan_freedreno.so` convention).
> - **Termux / Linux (`llama.cpp`, `mpv`, `FFmpeg`, `Zink`, `ncnn`, `vulkaninfo`):** Extract **`Parsnip_Termux_r11.tar.gz`** and run `./install_termux.sh`:
>   ```bash
>   tar -xzf Parsnip_Termux_r11.tar.gz && cd parsnip_termux && bash install_termux.sh
>   export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/parsnip_icd.json"
>   vulkaninfo --summary
>   ```

```diff
- [Other PanVK Builds] HMI-only binary -> useless in Termux, llama.cpp, mpv, FFmpeg, Zink
+ [Parsnip v9.0 r11]   Dual-Mode Binary (HMI + Khronos ICD v7) -> one .so for Emulators + Termux/AI

- [Other PanVK Builds] Static/missing VK_EXT_memory_budget -> Android LMK kills llama.cpp & Godot
+ [Parsnip v9.0 r11]   Live /proc/meminfo VK_EXT_memory_budget with 1.0/1.5/2.3 GiB OS headroom

- [Other PanVK Builds] KHR_cooperative_matrix ON -> 2.4x slower llama.cpp prefill (#30006)
+ [Parsnip v9.0 r11]   Cooperative matrix OFF by default + INT8/FP16 dotAccSatEXT + 4095 MiB SSBO

- [Other PanVK Builds] SAME_VA rejects MAP_FIXED -> Wine 32-bit "placed remap -5" black screen
+ [Parsnip v9.0 r11]   True /dev/dma_heap dma-buf VK_EXT_map_memory_placed + vkGetMemoryFdKHR

- [Other PanVK Builds] 13 @LIBC_R (API 30) symbols -> instant dlopen failure on Android 10
+ [Parsnip v9.0 r11]   C11 <threads.h> shimmed over pthread@LIBC (API 21) -> Android 10-17 clean

- [Other PanVK Builds] Unlisted gpu_id or CSF r32p1-r54p1 -> blackscreen or err=25 (ENOTTY)
+ [Parsnip v9.0 r11]   Generic arch_major Fallback + CSF Multi-uAPI Probe + slash-free meta.json
```

---

## Beyond Emulators: Local AI, Termux Linux/Zink, Media & Game Engines

| Workload | Enabled Parsnip v9.0 (`r11`) Capabilities | How to Run |
|---|---|---|
| **Local AI (`llama.cpp` / `ncnn` / `Whisper`)** | Khronos ICD v7, `VK_KHR_shader_integer_dot_product`, `8-bit`/`16-bit` storage, `FP16`/`INT8`, `4095 MiB` `maxStorageBufferRange`, live `VK_EXT_memory_budget`, `coopMatrix=OFF` | `VK_ICD_FILENAMES=$PREFIX/share/vulkan/icd.d/parsnip_icd.json llama-cli -ngl 99 -m model.gguf` |
| **Termux:X11 & Linux Desktop (`Zink` OpenGL 4.6)** | `VK_EXT_line_rasterization`, `VK_EXT_provoking_vertex`, `VK_EXT_color_write_enable`, `VK_EXT_robustness2` (`nullDescriptor`), `VK_EXT_custom_border_color`, timeline syncobj `WAIT_ANY` | `MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink VK_ICD_FILENAMES=... glxgears` |
| **Media & Video (`mpv` / `libplacebo` / `FFmpeg`)** | `VK_KHR_sampler_ycbcr_conversion`, `VK_EXT_pipeline_creation_cache_control`, `VK_EXT_external_memory_dma_buf`, async job pipelining | `VK_ICD_FILENAMES=... mpv --vo=gpu-next --gpu-api=vulkan video.mkv` |
| **Native Game Engines (`Godot 4` / `Unity`)** | Persistent Android `$TMPDIR` disk shader cache fallback, 3,000-object mass-teardown safety (`#119626`), live `VK_EXT_memory_budget`, `VK_EXT_robustness2` | Automatic via Android HAL or `VK_ICD_FILENAMES` |

---

## Architecture Overview

```text
  Adrenotools Emulators (HMI HAL)      Termux / AI / Media / Zink (Khronos ICD v7)
        │  dlsym("HMI")                       │  dlsym("vk_icdGetInstanceProcAddr")
        └──────────────────┬──────────────────┘
                           ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  Parsnip Dual-Mode Wrapper & Built-In BC1–BC7 (panvk_bcn_builtin.c) │
  │  • Loads /sdcard/Download/parsnip_env.txt & PARSNIP_LOG=1           │
  │  • GPU Compute BC1–BC7 decode, CopyImage/BlitImage, VK_EXT_multi_draw│
  └─────────────────────────────────────────────────────────────────────┘
                           ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  Mesa 27.0.0-devel PanVK Runtime & Valhall/Bifrost Compiler         │
  │  • Universal v6, v7, v9 (JM) + v10–v14 (CSF) + Generic Fallback     │
  │  • Vulkan 1.4.370 (141 exts), Live /proc/meminfo Budget, Disk Cache │
  └─────────────────────────────────────────────────────────────────────┘
                           ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  kbase_kmod Backend (src/panfrost/lib/kmod/kbase_kmod.c)            │
  │  • Auto-Probed JM Atom Layout + Async Reader + CSF Multi-uAPI Probe │
  │  • /dev/dma_heap Placed Memory + MEM_IMPORT + Timeline WAIT_ANY     │
  └─────────────────────────────────────────────────────────────────────┘
                           ▼
  Linux Kernel /dev/mali0 (mali_kbase) + /dev/dma_heap + ARM Mali Silicon
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the complete IOCTL table, atom layouts, and Mesa 27 patch breakdown.

---

## Silicon-Verified Benchmarks & 11-Suite Matrix (Mali-G57 MC2, Helio G99)

All 11 suites run **unprivileged** in a clean Android environment (`env -i PATH=/system/bin:/vendor/bin`, **no `su`**, **no `LD_LIBRARY_PATH`**) directly against the stripped `13 MiB` `vulkan.panvk_kbase.so`:

| # | Suite / Workload | Result | Measured Metric |
|---|---|---|---|
| 1 | **Dual-Mode Khronos ICD v7 + Live Memory Budget** | **PASS** | `ICD v7` (`NO HMI`), `141` exts, `maxSSBO=4095 MiB`, live `0.66 GiB` budget |
| 2 | **Local AI Quantized INT8/FP16 64×64 GEMM (`dotAccSatEXT`)** | **PASS** | **`4096/4096` exact match (`max_err=0.000000`)**, `coopMatrix=OFF` |
| 3 | **Godot 4 `#119626` Mass-Teardown (3,000 Objects)** | **PASS** | `VmRSS 277296 -> peak 281432 -> after 277504 KiB` (`net=+208 KiB`) |
| 4 | **Adaptive RAM-Tier Heap + `parsnip_env.txt` Override** | **PASS** | Auto `5.61 GiB` (8 GB phone) / override `0.50 -> 3.74 GiB` |
| 5 | **True `dma-buf` Placed Map + `vkGetMemoryFdKHR` + Cubemap** | **PASS** | `req==got`, `6/6` Cubemap `LOAD_OP_LOAD`, `64 CmdBufs +5.2 MiB` |
| 6 | **Eden/Switch `8×` PushDescriptor + `vkCmdClearAttachments`** | **PASS** | `px0=(255,128,0,255)`, zero `SIGSEGV` |
| 7 | **200× `ResetCommandPool` OOM Trim + `TS2` + `FP16` + `RTT`** | **PASS** | **`+0 KiB` VmRSS delta**, monotonic `TS2` (`delta=184230`) |
| 8 | **Vulkan 1.4.370 + `VK_EXT_robustness2` (`nullDescriptor`)** | **PASS** | `ssbo=0`, `tex=(0,0,0)`, `minmax` cleanly gated `v10+` |
| 9 | **Built-In GPU `BC1–BC7` + `CopyImage` + `BlitImage` + Spoof** | **PASS** | Bit-exact `BC1/3/5/6H/7`, `PARSNIP_SPOOF=amd` |
| 10 | **100-Frame AHB + Indirect Draw/Dispatch (Async)** | **PASS** | **`2,404.1 FPS`**, **`+0 KiB` VmRSS**, `0` Mali faults |
| 11 | **100-Frame AHB + Indirect Draw/Dispatch (Sync) + API-29 Check** | **PASS** | **`2,608.1 FPS`**, **`+0 KiB` VmRSS**, **0 `@LIBC_R` symbols**, `0` `dmesg` faults |

---

## `parsnip_env.txt` Configuration Reference

Create `/sdcard/Download/parsnip_env.txt` (or `/data/local/tmp/parsnip_env.txt`) with `KEY=VALUE` lines. Explicit environment variables always override file values.

| Key | Default | Description |
|---|---|---|
| `PARSNIP_HEAP_PERCENT` / `heap_memory_percent` | Auto (`0.35` / `0.50` / `0.75`) | Override `DEVICE_LOCAL` heap fraction (`0.30`–`0.90`). Auto-scales by total RAM. |
| `PANVK_BCN` | `1` | `1` enables built-in GPU `BC1–BC7` + `VK_EXT_multi_draw`; `0` bypasses completely. |
| `PARSNIP_SPOOF` | *(unset)* | Set to `amd`, `nvidia`, or `adreno` to override `vendorID`, `deviceID`, and `deviceName`. |
| `PARSNIP_COOP_MATRIX` | `0` | Opt-in `1` for `VK_KHR_cooperative_matrix` on `v11+` (OFF by default for `llama.cpp` speed). |
| `PARSNIP_ATOM_LAYOUT` | `auto` | JM `base_jd_atom` layout override: `auto`, `mtk72`, `arm72`, or `arm64`. |
| `PARSNIP_SYNC_SUBMIT` | `0` | `1` forces synchronous `poll+read` per submit (debugging async races). |
| `PANVK_NOAFBC` | `0` | `1` disables AFBC modifiers (linear fallback for debugging game artifacts). |
| `PARSNIP_LOG` | `0` | `1` writes session diagnostics to `/sdcard/Download/parsnip_log.txt`. |

---

## Hardware Scope & Honest Status

> [!WARNING]
> **Silicon Verification Scope, Format Honesty & CSF Beta Notice:**
> - **Valhall Gen 1 JM (`v9`, Mali-G57 MC2 on MediaTek Helio G99 / Android 16):** Fully silicon-verified across all 11 hardware suites with **zero Mali kernel faults**.
> - **Bifrost JM (`v6/v7`) & Valhall/5th-Gen CSF (`v10–v14`):** Compiled into the exact same dual-mode binary with JM atom auto-probing (`mtk72`/`arm72`/`arm64`) and CSF multi-uAPI struct probing (`r32p1–r54p1`); **CSF (`v10–v14`) is Beta** awaiting broader device testing on Dimensity 8000–9400 / Pixel 7–9.
> - **Honest Feature & Format Gates:** `VK_EXT_sampler_filter_minmax` is gated to `v10+` (`v9` hardware ignores `MALI_SAMPLER` reduction bits); `geometryShader` is gated to CSF `v10+`; Bifrost `v7` `UpdateAfterBind` remains gated to `v9+`; `VK_FORMAT_R5G5B5A1_UNORM_PACK16` / `B5G5R5A1_UNORM_PACK16` (LSB-alpha packed layout) are not faked on `v9` hardware (`A1R5G5B5_UNORM_PACK16` is native).

---

## Credits & Upstream Attribution

Parsnip is built upon the extraordinary work of the open-source graphics community:
- **[Mesa 3D Graphics Library](https://mesa3d.org/)** — Core Vulkan runtime (`vk_runtime`), NIR compiler infrastructure, and SPIR-V tooling.
- **Panfrost & PanVK Developers ([Collabora](https://www.collabora.com/) & Contributors)** — Valhall/Bifrost compiler backend, genxml hardware descriptors, and PanVK Vulkan driver architecture.
- **Android Emulation & Local AI Community** — Real-world testing insights across Winlator, DXVK, VKD3D, Eden, ARMSX2, `llama.cpp`, `mpv`, `Zink`, and Godot 4.

---

## License & Legal Notice

**Copyright © 2026 Ammar Ashraf (`playboiammav`)**

All Parsnip-authored components (`kbase_kmod.c`, `kbase_standalone_shims.c`, `panvk_bcn_builtin.c`, GLSL BCn compute shaders, standalone bare-metal tools, build scripts, and patches) are licensed under the **MIT License** (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) for full text.

Mesa 3D upstream code retains its original MIT / Expat licenses. *ARM*, *Mali*, *Bifrost*, *Valhall*, *Immortalis*, *Vulkan*, and *Android* are trademarks of their respective owners; Parsnip is an independent open-source project and is not affiliated with or endorsed by Arm Ltd., MediaTek, Samsung, Google, or Khronos Group.
