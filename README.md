<div align="center">

# Parsnip

**100-Issue Master Open-Source Mesa 27 PanVK Vulkan 1.4 Engine for Android `/dev/mali0` (`mali_kbase`)**

[![Vulkan 1.4.370](https://img.shields.io/badge/Vulkan-1.4.370-AC162C?style=for-the-badge&logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Mesa 27.0.0-devel](https://img.shields.io/badge/Mesa-27.0.0--devel-2B7A78?style=for-the-badge)](https://mesa3d.org/)
[![Android 10-17](https://img.shields.io/badge/Android-10--17%20arm64--v8a-3DDC84?style=for-the-badge&logo=android&logoColor=black)](#quick-install)
[![Mali v6-v14](https://img.shields.io/badge/Mali-v6--v14%20Universal-0091BD?style=for-the-badge)](#supported-processors--gpus)
[![Dual-Mode HMI+ICD](https://img.shields.io/badge/Dual--Mode-HMI%20%2B%20Khronos%20ICD-6F42C1?style=for-the-badge)](#beyond-emulators-local-ai-termux-linuxzink-media--game-engines)
[![MIT License](https://img.shields.io/badge/License-MIT-F59E0B?style=for-the-badge)](LICENSE)

</div>

> [!IMPORTANT]
> **Parsnip v11.0 (`r13`) — 100-Issue Master Fix Edition** brings open-source **Mesa 27 PanVK (Vulkan 1.4.370, 143 extensions)** directly to Android 10–17 devices running stock `/dev/mali0` (`mali_kbase`) kernels — **zero root required for Emulators & Termux, zero kernel patches, zero Termux runtime dependencies**. One single **Dual-Mode** binary (`vulkan.panvk_kbase.so`) exports BOTH Android **`HMI` HAL** AND **Khronos Vulkan ICD v7** — adding **ARMSX2 `ROAA`**, **Huawei Kirin 980/990 (`kirin56` + AFBC fix + `TS=0`)**, **bit-exact Depth-Only Blit (`D32_SFLOAT`/`D16_UNORM`)**, **`PARSNIP_FP16_CLAMP=1`**, **`2× MSAA` safe remap**, **50% VRAM-saving `PANVK_BC_MODE=lowmem`**, **D3D12 `robustBufferAccess2` + `robustImageAccess2` + `nullDescriptor`**, **MangoHud telemetry**, **`parsnip-probe` CLI**, and optional **Magisk / KernelSU systemless module**. See [docs/AUDIT_100_ISSUES.md](docs/AUDIT_100_ISSUES.md) for the complete 100-issue audit.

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

## Real-World Pitfalls vs. Parsnip v11.0 Solutions

> [!CAUTION]
> **Top real-world failures from our [100-Issue Ecosystem Audit](docs/AUDIT_100_ISSUES.md) in stock & community Mali drivers:**
> 1. **Depth-Only `D32_SFLOAT` Blit Returns `0.0` (Eden `BlitScaleHelper`):** AFBC on transfer depth images silently zeroes depth blits on Valhall `v9` JM.
> 2. **Huawei Kirin 980/990 Crashes & Scrambled Edges:** 56-byte `base_jd_atom`, `TS=0` timestamp clock, and Kirin AFBC layout mismatch.
> 3. **ARMSX2 Slowdowns, `2× MSAA` Crashes & Switch `FP16 Inf` Blackouts:** Missing `ROAA` caps PS2 *God of War* at 43 FPS; `VK_SAMPLE_COUNT_2_BIT` crashes Mali; `BC6H` `Inf` blacks out *Fire Emblem Engage*.
> 4. **Missing D3D12 `robustBufferAccess2` / `robustImageAccess2` & 4 GB BC1 OOMs:** Blocks `vkd3d-proton`; 32bpp `RGBA8` BC1 doubles VRAM on 4 GB devices.
> 5. **HAL-Only Drivers Lock Out Termux / AI / Media & `llama.cpp` #30006 Trap:** Missing Khronos ICD locks out `llama.cpp`/`mpv`/`Zink`; cooperative matrix slows Mali LLM prefill by **2.4×**.
> 6. **Android 10 `@LIBC_R` Crash, MT6789 `bits=0` Swapchain, & `v14` CSF Hang:** 13 API-30+ `<threads.h>` symbols break Android 10; `TILER_IR` hangs `Mali-G1-Ultra` (`v14`).

> [!TIP]
> **Quick Install & Golden Settings — Zero Root for Emulators & Termux:**
> - **Adrenotools Emulators** (`Winlator`, `Cmod`, `Bannerlator`, `GameHub`, `Eden`, `Citron`, `Sudachi`, `Dolphin`, `PPSSPP`, `Azahar`): Install **`Parsnip_Universal_r13.zip`** from [Releases](../../releases). Set software BCn decoding to **`None` / `Disabled`**; on 4 GB phones set `bc_mode=lowmem` in `/sdcard/Download/parsnip_env.txt`.
> - **ARMSX2:** Install **`Parsnip_Universal_r13_ARMSX2.zip`** (`libvulkan_freedreno.so`, includes `ROAA` for PS2 speedups).
> - **Termux / Linux (`llama.cpp`, `mpv`, `FFmpeg`, `Zink`, `ncnn`, `parsnip-probe`):**
>   ```bash
>   tar -xzf Parsnip_Termux_r13.tar.gz && cd parsnip_termux && bash install_termux.sh
>   export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/parsnip_icd.json"
>   parsnip-probe
>   # Termux:X11 + Zink OpenGL 4.6 golden env:
>   MESA_VK_WSI_DEBUG=sw LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink glxgears
>   ```
> - **System-Wide Root (Optional — Magisk / KernelSU / APatch):** Flash **`Parsnip_Magisk_SystemWide_r13.zip`** (never modifies real `/vendor`; see Safety Warning below).

```diff
- [Other PanVK Builds] Depth D32_SFLOAT BlitImage returns 0.0 (Eden BlitScaleHelper broken)
+ [Parsnip v11.0 r13]  Depth transfer AFBC fix + compute depth blit -> exact 0.3750 readback

- [Other PanVK Builds] ROAA disabled on v9, 2x MSAA crashes, BC6H Inf bloom blacks out screen
+ [Parsnip v11.0 r13]  ROAA + ASTC decode + EDS3 active, 2x MSAA safe remap, PARSNIP_FP16_CLAMP=1

- [Other PanVK Builds] Kirin 980/990 56B atom/AFBC/TS=0 crash & v14 G1-Ultra Tiler IR hang
+ [Parsnip v11.0 r13]  kirin56 probe + auto-Linear + 1 GHz TS fallback + v14 Tiler IR auto-OFF

- [Other PanVK Builds] robust2 OFF on v9 & 32bpp BC1 OOMs 4 GB devices
+ [Parsnip v11.0 r13]  Silicon-verified robustBuf2/Img2 + PANVK_BC_MODE=lowmem (50% VRAM saved)

- [Other PanVK Builds] HMI-only binary & 13 @LIBC_R (API 30) symbols crash Android 10
+ [Parsnip v11.0 r13]  Dual-Mode HMI + Khronos ICD v7, parsnip-probe CLI, 0 @LIBC_R (Android 10-17)
```

---

## Beyond Emulators: Local AI, Termux Linux/Zink, Media & Game Engines

| Workload | Enabled Parsnip v11.0 (`r13`) Capabilities | Example Command |
|---|---|---|
| **Local AI (`llama.cpp` / `ncnn` / `Whisper`)** | Khronos ICD v7, `VK_KHR_shader_integer_dot_product`, `8-bit`/`16-bit` storage, `FP16`/`INT8`, `4095 MiB` SSBO, live `VK_EXT_memory_budget`, `coopMatrix=OFF` | `VK_ICD_FILENAMES=$PREFIX/share/vulkan/icd.d/parsnip_icd.json llama-cli -ngl 99 -m model.gguf` |
| **Termux:X11 & Linux (`Zink` OpenGL 4.6)** | `logicOp`, `dualSrcBlend`, `wideLines`, `VK_EXT_line_rasterization`, `VK_EXT_provoking_vertex`, `VK_EXT_color_write_enable`, timeline `WAIT_ANY` | `MESA_VK_WSI_DEBUG=sw LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink glxgears` |
| **Media (`mpv` / `libplacebo` / `FFmpeg`)** | `VK_KHR_sampler_ycbcr_conversion`, `VK_EXT_pipeline_creation_cache_control`, `dma-buf` external memory, async pipelining | `VK_ICD_FILENAMES=... mpv --vo=gpu-next --gpu-api=vulkan video.mkv` |
| **Native Engines (`Godot 4` / `Unity`)** | `$TMPDIR` disk shader cache fallback, 3,000-object `#119626` teardown verified, `robust2`, `ROAA`, `EDS3`, live memory budget | Automatic via Adrenotools, Magisk, or `VK_ICD_FILENAMES` |

---

## Silicon-Verified 13-Suite Matrix (Mali-G57 MC2, MediaTek Helio G99)

All 13 suites run **unprivileged** in a clean Android environment (`env -i PATH=/system/bin:/vendor/bin`, **no `su`**, **no `LD_LIBRARY_PATH`**) against the stripped `13 MiB` `vulkan.panvk_kbase.so`:

| # | Suite / Workload | Result | Measured Metric |
|---|---|---|---|
| 1 | **100-Issue Master (`r13`): `ROAA`, `11,664 B`, `63×63`, Depth Blit, `FP16 Clamp`, `2× MSAA`** | **PASS** | `143` exts, `ROAA=YES`, `3969/3969` odd63, `D32 64->32=0.3750`, `BC6H<=65504`, `2x->4x` OK |
| 2 | **D3D12 `robustBufferAccess2` / `robustImageAccess2` + `lowmem` BC1 + 5× Resubmit + HUD** | **PASS** | OOB `0x0`/`(0,0,0,0)`, **50.0% VRAM saved** + `CopyImage`, `5/5` resubmit, `parsnip_stats.txt` OK |
| 3 | **`parsnip-probe` Zero-Dep Diagnostic CLI** | **PASS** | `9.3 KiB` (`libdl/libm/libc` only), `HMI=YES / ICD v7`, `ROAA/ASTC/EDS3` report |
| 4 | **Dual-Mode Khronos ICD v7 + Live Memory Budget + AI GEMM + Godot 3,000** | **PASS** | `4096/4096` INT8/FP16 GEMM (`max_err=0.000000`), Godot teardown `+184 KiB` |
| 5 | **Adaptive RAM-Tier Heap + `parsnip_env.txt` Override** | **PASS** | Auto `5.61 GiB` (8 GB phone) / override `0.50 -> 3.74 GiB` |
| 6 | **True `dma-buf` Placed Map + `vkGetMemoryFdKHR` + Cubemap** | **PASS** | `req==got`, `6/6` Cubemap `LOAD_OP_LOAD`, `64 CmdBufs +5.2 MiB` |
| 7 | **Eden/Switch `8×` PushDescriptor + `vkCmdClearAttachments`** | **PASS** | `px0=(255,128,0,255)`, zero `SIGSEGV` |
| 8 | **200× `ResetCommandPool` OOM Trim + `TS2` + `FP16` + `RTT`** | **PASS** | **`+0–4 KiB` VmRSS**, monotonic `TS2`, `RTT` exact |
| 9 | **Vulkan 1.4.370 + `VK_EXT_robustness2` (`nullDescriptor`)** | **PASS** | `ssbo=0`, `tex=(0,0,0)`, `minmax` cleanly gated `v10+` |
| 10 | **`PARSNIP_SPOOF=amd` + `BCn CopyImage` + `BCn BlitImage`** | **PASS** | `vendorID=0x1002`, exact copy & blit |
| 11 | **Built-In GPU `BC1–BC7` (`failures=0`)** | **PASS** | Bit-exact `BC1/3/5/6H/7` |
| 12 | **100-Frame AHB + Indirect Stress (Async)** | **PASS** | **`2,327.6 FPS`**, **`+0 KiB` VmRSS**, `0` Mali faults |
| 13 | **100-Frame AHB + Indirect Stress (Sync) + API-29 Check** | **PASS** | **`1,710.2 FPS`**, **`+0 KiB` VmRSS**, **0 `@LIBC_R`**, **0 `dmesg` faults** |

---

## `parsnip_env.txt` Configuration Reference

Create `/sdcard/Download/parsnip_env.txt` (or `/data/local/tmp/parsnip_env.txt`) with `KEY=VALUE` lines. Explicit environment variables always override file values.

| Key | Default | Description |
|---|---|---|
| `PARSNIP_HEAP_PERCENT` / `heap_memory_percent` | Auto (`0.35`/`0.50`/`0.75`) | Override `DEVICE_LOCAL` heap fraction (`0.30`–`0.90`). |
| `PANVK_BCN` / `bcn` | `1` | `1` enables built-in GPU `BC1–BC7` + `VK_EXT_multi_draw`; `0` bypasses completely. |
| `PANVK_BC_MODE` / `bc_mode` | `exact` | `exact` (`RGBA8`) or `lowmem` (`R5G6B5` for `BC1`, **50% VRAM saved** + working `CopyImage`). |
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
> - **Valhall Gen 1 JM (`v9`, Mali-G57 MC2):** Fully silicon-verified across all 13 suites (**0 Mali faults**). Full 100-issue breakdown in [docs/AUDIT_100_ISSUES.md](docs/AUDIT_100_ISSUES.md).
> - **CSF (`v10–v14`) Beta & `v15+`:** `v10–v14` CSF is compiled into the same binary with multi-uAPI struct probing (`r32p1–r54p1`) and `v14` Tiler IR auto-OFF; awaits broader real-hardware testing on Dimensity 8000–9400 / Pixel 7–9. **Mali `v15+` (`Mali-G2-Ultra-NX`)** is not yet supported by upstream Mesa 27 PanVK and emits a clear diagnostic log.
> - **Magisk / KernelSU System-Wide Module Safety:** `Parsnip_Magisk_SystemWide_r13.zip` never modifies `/vendor` — it mounts systemlessly at boot. To recover if a ROM's SystemUI fails to boot, use Magisk/KernelSU Safe Mode or `adb wait-for-device shell rm -rf /data/adb/modules/parsnip_mali_vulkan`.

---

## Credits & Upstream Attribution

Parsnip is built upon the extraordinary work of the open-source graphics community:
- **[Mesa 3D Graphics Library](https://mesa3d.org/)** — Core Vulkan runtime (`vk_runtime`), NIR compiler infrastructure, and SPIR-V tooling.
- **Panfrost & PanVK Developers ([Collabora](https://www.collabora.com/) & Contributors)** — Valhall/Bifrost compiler backend, genxml hardware descriptors, and PanVK Vulkan driver architecture.
- **Android Emulation & Local AI Community** — Real-world testing insights across Winlator, DXVK, `vkd3d-proton`, Eden, ARMSX2, `llama.cpp`, `mpv`, `Zink`, and Godot 4.

---

## License & Legal Notice

**Copyright © 2026 Ammar Ashraf (`playboiammav`)**

All Parsnip-authored components (`kbase_kmod.c`, `kbase_standalone_shims.c`, `panvk_bcn_builtin.c`, GLSL BCn & depth-blit compute shaders, `parsnip-probe`, standalone bare-metal tools, Magisk module scripts, build scripts, and patches) are licensed under the **MIT License** (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) for full text.

Mesa 3D upstream code retains its original MIT / Expat licenses. *ARM*, *Mali*, *Bifrost*, *Valhall*, *Immortalis*, *Vulkan*, and *Android* are trademarks of their respective owners; Parsnip is an independent open-source project and is not affiliated with or endorsed by Arm Ltd., MediaTek, Samsung, Google, Huawei, or Khronos Group.
