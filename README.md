<div align="center">

# Parsnip

**16 KiB Android 10–17 Open-Source Mesa 27 PanVK Vulkan 1.4 Engine for `/dev/mali0` (`mali_kbase`)**

[![Vulkan 1.4.370](https://img.shields.io/badge/Vulkan-1.4.370-AC162C?style=for-the-badge&logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Mesa 27.0.0-devel](https://img.shields.io/badge/Mesa-27.0.0--devel-2B7A78?style=for-the-badge)](https://mesa3d.org/)
[![Android 10-17 16K](https://img.shields.io/badge/Android-10--17%20%284K%2F16K%29-3DDC84?style=for-the-badge&logo=android&logoColor=black)](#quick-install)
[![Mali v6-v14](https://img.shields.io/badge/Mali-v6--v14%20Universal-0091BD?style=for-the-badge)](#supported-processors--gpus)
[![Dual-Mode HMI+ICD](https://img.shields.io/badge/Dual--Mode-HMI%20%2B%20Khronos%20ICD-6F42C1?style=for-the-badge)](#beyond-emulators-local-ai-termux-linuxzink-media--game-engines)
[![MIT License](https://img.shields.io/badge/License-MIT-F59E0B?style=for-the-badge)](LICENSE)

</div>

> [!IMPORTANT]
> **Parsnip v12.0 (`r14`) — 16 KiB Page-Size & Block-4×4 Turbo Edition** brings open-source **Mesa 27 PanVK (Vulkan 1.4.370, 143 extensions)** directly to Android 10–17 devices (both **4 KiB and 16 KiB kernels**) running stock `/dev/mali0` (`mali_kbase`) — **zero root required for Emulators & Termux, zero kernel patches, zero Termux runtime dependencies**. Every binary (`vulkan.panvk_kbase.so`, `libVkLayer_mali_compat.so`, `parsnip-probe`) is **`Align 0x4000` (16 KiB)** aligned, Dual-Mode (**Android `HMI` HAL + Khronos ICD v7**), and verified across **14 unprivileged silicon suites** with **0 Mali kernel faults**. See [docs/AUDIT_100_ISSUES.md](docs/AUDIT_100_ISSUES.md) and [NOTICE.md](NOTICE.md).

---

## Supported Processors & GPUs

> [!NOTE]
> **Complete Supported Mali Silicon Directory (`v6–v14` inside one binary):**
> - **MediaTek Helio & Dimensity (JM `v6/v7/v9` & CSF `v10–v14`):** Helio G80/G85/G88/G90T/G95/G96/G99/G100 (`Mali-G52`, `Mali-G76`, `Mali-G57 MC2`), Dimensity 700/800/810/900/1080/1200/6020/7050 (`Mali-G57`, `Mali-G68`, `Mali-G77`), Dimensity 8000/8100/8200/8300/9000/9200/9300/9400 (`Mali-G610`, `Mali-G710`, `Immortalis-G715`, `Immortalis-G720`, `Immortalis-G925`).
> - **Samsung Exynos:** Exynos 9611 (`Mali-G72`), Exynos 9820/9825 (`Mali-G76`), Exynos 990/1080/2100 (`Mali-G77`, `Mali-G78`), Exynos 1280/1330/1380 (`Mali-G68`). *(Mali models only; Xclipse excluded.)*
> - **Google Tensor:** Tensor G1 (`Mali-G78 MP20`), Tensor G2 (`Mali-G710 MP7`), Tensor G3 (`Immortalis-G715s`), Tensor G4 (`Mali-G715`).
> - **Huawei Kirin:** Kirin 970/980/990 (`Mali-G72`, `Mali-G76` with `kirin56` atom probe, auto-Linear AFBC fix & `TS=0` fallback), Kirin 810/820 (`Mali-G52`/`G57`), Kirin 9000 (`Mali-G78 MP24`).
> - **Unisoc & Rockchip:** Unisoc T606/T610/T612/T616/T618/T760/T820 (`Mali-G52`, `Mali-G57`), Rockchip RK3588/RK3568 (`Mali-G52`, `Mali-G610`).
> - **Universal Generic Fallback:** Any unlisted Mali `gpu_id` (`v6–v14`) automatically receives safe baseline capabilities matching its `arch_major` — eliminating unknown-GPU blackscreens.

---

## Real-World Pitfalls vs. Parsnip v12.0 Solutions

> [!CAUTION]
> **Why stock & community Mali PanVK builds fail on modern Android 10–17 devices:**
> 1. **4 KiB ELF Alignment Fails `dlopen` on Android 15–17 16 KiB Devices:** Standard 4 KiB `PT_LOAD` binaries are rejected by Android's 16 KiB dynamic linker; hardcoded `4096` `mmap` calls fail at runtime.
> 2. **Per-Pixel BCn Decoders Waste 16× Bandwidth:** Decoding the same 4×4 BC block header 16 times across 16 threads stalls texture streaming in DXVK & Switch emulators.
> 3. **Depth-Only `D32_SFLOAT` Blit Returns `0.0` (Eden `BlitScaleHelper`):** AFBC on transfer depth images zeroes depth blits on Valhall `v9` JM.
> 4. **Huawei Kirin 980/990 Crashes, ARMSX2 Missing `ROAA`, `2× MSAA` Crashes & Switch `FP16 Inf` Blackouts:** 56B atoms, `TS=0`, missing `ROAA`, and unclamped `BC6H` `Inf` break real games.
> 5. **Missing D3D12 `robustBufferAccess2`/`robustImageAccess2` & 4 GB BC1 OOMs:** Blocks `vkd3d-proton`; 32bpp `RGBA8` BC1 doubles VRAM on 4 GB phones.
> 6. **HAL-Only Binaries, `llama.cpp` #30006 Trap & Android 10 `@LIBC_R` Crash:** Missing Khronos ICD locks out Termux/AI/Media; cooperative matrix slows Mali LLM prefill **2.4×**; 13 `@LIBC_R` symbols break Android 10.

> [!TIP]
> **Quick Install & Golden Settings — Zero Root for Emulators & Termux:**
> - **Adrenotools Emulators** (`Winlator`, `Cmod`, `Bannerlator`, `GameHub`, `Eden`, `Citron`, `Sudachi`, `Dolphin`, `PPSSPP`, `Azahar`): Install **`Parsnip_Universal_r14.zip`** from [Releases](../../releases). Set software BCn decoding to **`None` / `Disabled`**; on 4 GB phones set `bc_mode=lowmem` in `/sdcard/Download/parsnip_env.txt`.
> - **ARMSX2:** Install **`Parsnip_Universal_r14_ARMSX2.zip`** (`libvulkan_freedreno.so`, `ROAA` enabled).
> - **Termux / Linux (`llama.cpp`, `mpv`, `FFmpeg`, `Zink`, `ncnn`, `parsnip-probe`):**
>   ```bash
>   tar -xzf Parsnip_Termux_r14.tar.gz && cd parsnip_termux && bash install_termux.sh
>   export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/parsnip_icd.json"
>   parsnip-probe
>   # Termux:X11 + Zink OpenGL 4.6 golden env:
>   MESA_VK_WSI_DEBUG=sw LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink glxgears
>   ```
> - **System-Wide Root (Optional — Magisk / KernelSU / APatch):** Flash **`Parsnip_Magisk_SystemWide_r14.zip`** (never modifies real `/vendor`; see Safety Warning below).

```diff
- [Other PanVK Builds] 4 KiB PT_LOAD ELF & hardcoded 4096 mmap -> rejected on Android 15-17 16K devices
+ [Parsnip v12.0 r14]  All binaries Align 0x4000 (16 KiB) + dynamic sysconf(_SC_PAGESIZE) runtime

- [Other PanVK Builds] Per-pixel BC1 decode (65,536 workgroups/1K) & broken 2D array BCn layers
+ [Parsnip v12.0 r14]  Block-4x4 Turbo BC1 (1.40 ms / 1024x1024) + 4-layer Array BC1 & 3D support

- [Other PanVK Builds] Depth D32_SFLOAT Blit returns 0.0, ROAA off on v9, Kirin 980/990 crashes
+ [Parsnip v12.0 r14]  Exact 0.3750 depth blit, ROAA + ASTC + EDS3 active, kirin56 + auto-Linear

- [Other PanVK Builds] robust2 OFF on v9, 32bpp BC1 OOMs 4 GB devices, 2x MSAA crashes Mali
+ [Parsnip v12.0 r14]  Silicon-verified robustBuf2/Img2, lowmem BC1 (50% VRAM), 2x MSAA safe remap

- [Other PanVK Builds] HMI-only binary & 13 @LIBC_R (API 30) symbols crash Android 10
+ [Parsnip v12.0 r14]  Dual-Mode HMI + Khronos ICD v7, parsnip-probe CLI, 0 @LIBC_R (Android 10-17)
```

---

## Beyond Emulators: Local AI, Termux Linux/Zink, Media & Game Engines

| Workload | Enabled Parsnip v12.0 (`r14`) Capabilities | Example Command |
|---|---|---|
| **Local AI (`llama.cpp` / `ncnn` / `Whisper`)** | Khronos ICD v7, `VK_KHR_shader_integer_dot_product`, `8-bit`/`16-bit` storage, `FP16`/`INT8`, `4095 MiB` SSBO, live `VK_EXT_memory_budget`, `coopMatrix=OFF` | `VK_ICD_FILENAMES=$PREFIX/share/vulkan/icd.d/parsnip_icd.json llama-cli -ngl 99 -m model.gguf` |
| **Termux:X11 & Linux (`Zink` OpenGL 4.6)** | `logicOp`, `dualSrcBlend`, `wideLines`, `VK_EXT_depth_clip_control`, `VK_EXT_border_color_swizzle`, `VK_EXT_image_2d_view_of_3d`, `VK_EXT_scalar_block_layout` | `MESA_VK_WSI_DEBUG=sw LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink glxgears` |
| **Media (`mpv` / `libplacebo` / `FFmpeg`)** | `VK_KHR_sampler_ycbcr_conversion`, `VK_EXT_pipeline_creation_cache_control`, `dma-buf` external memory, async pipelining | `VK_ICD_FILENAMES=... mpv --vo=gpu-next --gpu-api=vulkan video.mkv` |
| **Native Engines (`Godot 4` / `Unity`)** | `$TMPDIR` disk shader cache fallback, 3,000-object `#119626` teardown verified, `robust2`, `ROAA`, `EDS3`, live memory budget | Automatic via Adrenotools, Magisk, or `VK_ICD_FILENAMES` |

---

## Silicon-Verified 14-Suite Matrix (Mali-G57 MC2, MediaTek Helio G99)

All 14 suites run **unprivileged** in a clean Android environment (`env -i PATH=/system/bin:/vendor/bin`, **no `su`**, **no `LD_LIBRARY_PATH`**) against the stripped `13 MiB` `16 KiB`-aligned `vulkan.panvk_kbase.so`:

| # | Suite / Workload | Result | Measured Metric |
|---|---|---|---|
| 1 | **`16 KiB` ELF + Block-4×4 Turbo BC1 (`1024×1024`) + 4-Layer Array + Mesa 27 Exts (`r14`)** | **PASS** | `Align 0x4000`, **`1.40 ms`** (`1024×1024` BC1), 4/4 Array layers exact, `2dView3d/scalar/depthClip/borderSwizzle=YES` |
| 2 | **100-Issue Master (`r13`): `ROAA`, `11,664 B`, `63×63`, Depth Blit, `FP16 Clamp`, `2× MSAA`** | **PASS** | `143` exts, `ROAA=YES`, `3969/3969` odd63, `D32 64->32=0.3750`, `BC6H<=65504`, `2x->4x` OK |
| 3 | **D3D12 `robustBufferAccess2`/`robustImageAccess2` + `lowmem` BC1 + 5× Resubmit + HUD (`r12`)** | **PASS** | OOB `0x0`/`(0,0,0,0)`, **50.0% VRAM saved** + `CopyImage`, `5/5` resubmit, `parsnip_stats.txt` OK |
| 4 | **`parsnip-probe` Zero-Dep `16 KiB` Diagnostic CLI** | **PASS** | `Align 0x4000`, `libdl/libm/libc` only, `HMI=YES / ICD v7`, `ROAA/ASTC/EDS3=YES` |
| 5 | **Dual-Mode Khronos ICD v7 + Live Memory Budget + AI GEMM + Godot 3,000 (`r11`)** | **PASS** | `4096/4096` INT8/FP16 GEMM (`max_err=0.000000`), Godot teardown `+216 KiB` |
| 6 | **Adaptive RAM-Tier Heap + `parsnip_env.txt` Override (`r10`)** | **PASS** | Auto `5.61 GiB` (8 GB phone) / override `0.50 -> 3.74 GiB` |
| 7 | **True `dma-buf` Placed Map + `vkGetMemoryFdKHR` + Cubemap (`r9`)** | **PASS** | `req==got`, `6/6` Cubemap `LOAD_OP_LOAD`, `64 CmdBufs +5.2 MiB` |
| 8 | **Eden/Switch `8×` PushDescriptor + `vkCmdClearAttachments` (`r8`)** | **PASS** | `px0=(255,128,0,255)`, zero `SIGSEGV` |
| 9 | **200× `ResetCommandPool` OOM Trim + `TS2` + `FP16` + `RTT` (`r6`)** | **PASS** | **`+4 KiB` VmRSS**, monotonic `TS2` (`delta=67693`), `RTT` exact |
| 10 | **Vulkan 1.4.370 + `VK_EXT_robustness2` (`nullDescriptor`) (`r5`)** | **PASS** | `ssbo=0`, `tex=(0,0,0)`, `minmax` cleanly gated `v10+` |
| 11 | **`PARSNIP_SPOOF=amd` + `BCn CopyImage` + `BCn BlitImage` (`r4`)** | **PASS** | `vendorID=0x1002`, exact copy & blit |
| 12 | **Built-In GPU `BC1–BC7` (`failures=0`) (`r3`)** | **PASS** | Bit-exact `BC1/3/5/6H/7` |
| 13 | **100-Frame AHB + Indirect Stress (Async) (`r2`)** | **PASS** | **`1,487.0 FPS`**, `+4 KiB` VmRSS, `0` Mali faults |
| 14 | **100-Frame AHB + Indirect Stress (Sync) + API-29 Check (`r2`)** | **PASS** | **`3,630.3 FPS`**, **`+0 KiB` VmRSS**, **0 `@LIBC_R`**, **0 `dmesg` faults** |

---

## `parsnip_env.txt` Configuration Reference

Create `/sdcard/Download/parsnip_env.txt` (or `/data/local/tmp/parsnip_env.txt`) with `KEY=VALUE` lines. Explicit environment variables always override file values.

| Key | Default | Description |
|---|---|---|
| `PARSNIP_HEAP_PERCENT` / `heap_memory_percent` | Auto (`0.35`/`0.50`/`0.75`) | Override `DEVICE_LOCAL` heap fraction (`0.30`–`0.90`). |
| `PANVK_BCN` / `bcn` | `1` | `1` enables built-in GPU `BC1–BC7` + `VK_EXT_multi_draw`; `0` bypasses completely. |
| `PANVK_BC_MODE` / `bc_mode` | `exact` | `exact` (`RGBA8`) or `lowmem` (`R5G6B5` for `BC1`, **50% VRAM saved** + working `CopyImage`). |
| `PARSNIP_BC_STAGING_CACHE` / `bc_staging_cache` | `auto` | Staging memory policy (`auto`, `cached`, or `uncached`). |
| `PARSNIP_FP16_CLAMP` / `fp16_clamp` | `0` | `1` clamps `BC6H` HDR outputs to finite `[-65504.0, +65504.0]` (Switch bloom fix). |
| `PARSNIP_MSAA2X_FALLBACK` / `msaa2x_fallback` | `4x` | Safely remaps unsupported `2× MSAA` (`VK_SAMPLE_COUNT_2_BIT`) to `4x`, `1x`, or `off`. |
| `PARSNIP_HUD_STATS` / `hud_stats` | `0` | `1` writes live `gpu_load_pct`, `vram_used_mb`, `vram_budget_mb`, `submits_per_sec`. |
| `PARSNIP_ATOM_LAYOUT` / `atom_layout` | `auto` | JM atom layout override: `auto`, `mtk72`, `arm72`, `arm64`, or `kirin56`. |
| `PARSNIP_FORCE_LINEAR` / `force_linear` | `0` | `1` disables AFBC (auto-enabled on Huawei Kirin SoCs). |
| `PARSNIP_FORCE_SYNC` / `force_sync` | `0` | `1` enforces extra cache sync (Linux 5.10 coherency guard). |
| `PANVK_KBASE_TILER_IR` / `tiler_ir` | Auto (`1` `v11–13`, `0` `v14`) | Controls CSF Tiler OOM Incremental Rendering (`0` or `1`). |
| `PARSNIP_SPOOF` / `spoof` | *(unset)* | `amd`, `nvidia`, or `adreno` GPU identity spoofing. |
| `PARSNIP_SYNC_SUBMIT` / `sync` | `0` | `1` forces synchronous `poll+read` per submit (debug mode). |
| `PARSNIP_LOG` / `log` | `0` | `1` writes session diagnostics to `/sdcard/Download/parsnip_log.txt`. |

---

## Hardware Scope, Honest Limits & Magisk Safety

> [!WARNING]
> **Honest Feature Matrix, CSF Beta, `v15+` & Magisk Bootloop-Safe Notice:**
> - **Valhall Gen 1 JM (`v9`, Mali-G57 MC2):** Fully silicon-verified across all 14 suites (**0 Mali faults**). Full 100-issue breakdown in [docs/AUDIT_100_ISSUES.md](docs/AUDIT_100_ISSUES.md). `VK_EXT_conservative_rasterization` is honestly gated to `v11+` hardware.
> - **CSF (`v10–v14`) Beta & `v15+`:** `v10–v14` CSF is compiled into the same `16 KiB`-aligned binary with multi-uAPI struct probing (`r32p1–r54p1`) and `v14` Tiler IR auto-OFF; awaits broader real-hardware testing on Dimensity 8000–9400 / Pixel 7–9. **Mali `v15+` (`Mali-G2-Ultra-NX`)** emits a clear diagnostic log.
> - **Magisk / KernelSU System-Wide Module Safety:** `Parsnip_Magisk_SystemWide_r14.zip` never modifies `/vendor` — it mounts systemlessly at boot. To recover if a ROM's SystemUI fails to boot, use Magisk/KernelSU Safe Mode or `adb wait-for-device shell rm -rf /data/adb/modules/parsnip_mali_vulkan`.

---

## Credits & Upstream Attribution

Parsnip is built upon the extraordinary work of the open-source graphics community:
- **[Mesa 3D Graphics Library](https://mesa3d.org/)** — Core Vulkan runtime (`vk_runtime`), NIR compiler infrastructure, and SPIR-V tooling.
- **Panfrost & PanVK Developers ([Collabora](https://www.collabora.com/) & Contributors)** — Valhall/Bifrost compiler backend, genxml hardware descriptors, and PanVK Vulkan driver architecture.
- **Android Emulation & Local AI Community** — Real-world testing insights across Winlator, DXVK, `vkd3d-proton`, Eden, ARMSX2, `llama.cpp`, `mpv`, `Zink`, and Godot 4.

---

## License & Legal Notice

**Copyright © 2026-2027 Ammar Ashraf**

Licensed under the **MIT License** (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) for license terms and [NOTICE.md](NOTICE.md) for full authorship, third-party attributions, clean-room statement, trademark disclaimers, and warranty notice.
