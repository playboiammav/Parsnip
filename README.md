<div align="center">

# Parsnip

**200-Issue Master Open-Source Mesa 27 PanVK Vulkan 1.4 Engine for Android `/dev/mali0` (`mali_kbase`)**

[![Vulkan 1.4.370](https://img.shields.io/badge/Vulkan-1.4.370-AC162C?style=for-the-badge&logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Mesa 27.0.0-devel](https://img.shields.io/badge/Mesa-27.0.0--devel-2B7A78?style=for-the-badge)](https://mesa3d.org/)
[![Android 10-17 16K](https://img.shields.io/badge/Android-10--17%20%284K%2F16K%29-3DDC84?style=for-the-badge&logo=android&logoColor=black)](#quick-install)
[![Mali v6-v14](https://img.shields.io/badge/Mali-v6--v14%20Universal-0091BD?style=for-the-badge)](#supported-processors--gpus)
[![Dual-Mode HMI+ICD](https://img.shields.io/badge/Dual--Mode-HMI%20%2B%20Khronos%20ICD-6F42C1?style=for-the-badge)](#beyond-emulators-local-ai-termux-linuxzink-media--game-engines)
[![MIT License](https://img.shields.io/badge/License-MIT-F59E0B?style=for-the-badge)](LICENSE)

</div>

> [!IMPORTANT]
> **Parsnip v13.0 (`r15`) — 200-Issue Master Edition** brings open-source **Mesa 27 PanVK (Vulkan 1.4.370 on `v9–v14`, Vulkan 1.3.370 on Bifrost `v6/v7`, 143 extensions)** directly to Android 10–17 devices (**4 KiB and 16 KiB kernels**) running stock `/dev/mali0` (`mali_kbase`) — **zero root required for Emulators & Termux, zero kernel patches, zero Termux runtime dependencies**. Every binary is **`Align 0x4000` (16 KiB)** aligned, embeds immutable **`.note.parsnip`** authorship provenance (`parsnip-probe --verify` / `--json`), ships **Block-4×4 Turbo BC1–BC5 + `lowmem` BC1/BC3**, **per-app `[package.name]` profiles**, and a **GPU Hang Watchdog (`PARSNIP_WATCHDOG_MS`)**, verified across **15 unprivileged silicon suites** with **0 Mali kernel faults**. See [docs/AUDIT_100_ISSUES.md](docs/AUDIT_100_ISSUES.md), [docs/AUDIT_200_ISSUES.md](docs/AUDIT_200_ISSUES.md), and [NOTICE.md](NOTICE.md).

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

## Real-World Pitfalls vs. Parsnip v13.0 Solutions

> [!CAUTION]
> **Why stock & community Mali drivers break across Emulators, WebGPU, Local AI, Media & Android 15–17:**
> 1. **`wgpu#8643` Shared-Memory Atomic Corruption & `Flycast #1356` Subpass Blackscreens:** Proprietary Mali drivers drop workgroup `atomicAdd` increments and corrupt 3-subpass `VK_SUBPASS_EXTERNAL` chains.
> 2. **4 KiB ELF Alignment Fails `dlopen` on Android 15–17 16 KiB Devices:** Standard 4 KiB `PT_LOAD` binaries are rejected by Android's 16 KiB dynamic linker.
> 3. **Broken Shaders Freeze Phones Forever & 32bpp BC1/BC3 OOMs 4 GB Devices:** Infinite `INT64_MAX` waits lock up the UI; full RGBA8 BC1/BC3 doubles VRAM usage.
> 4. **Depth-Only `D32_SFLOAT` Blit Returns `0.0` (Eden `BlitScaleHelper`):** AFBC on transfer depth images zeroes depth blits on Valhall `v9` JM.
> 5. **Huawei Kirin 980/990 Crashes, Missing `ROAA`, `2× MSAA` Crashes & Switch `FP16 Inf` Blackouts:** 56B atoms, `TS=0`, missing `ROAA`, and unclamped `BC6H` `Inf` break real games.
> 6. **HAL-Only Binaries, `llama.cpp` #30006 Trap & Android 10 `@LIBC_R` Crash:** Missing Khronos ICD locks out Termux/AI/Media; cooperative matrix slows Mali LLM prefill **2.4×**; 13 `@LIBC_R` symbols break Android 10.

> [!TIP]
> **Quick Install & Golden Settings — Zero Root for Emulators & Termux:**
> - **Adrenotools Emulators** (`Winlator`, `Cmod`, `Bannerlator`, `GameHub`, `Eden`, `Citron`, `Sudachi`, `Dolphin`, `PPSSPP`, `Azahar`): Install **`Parsnip_Universal_r15.zip`** from [Releases](../../releases). Set software BCn decoding to **`None` / `Disabled`**. Use per-app `[package.name]` sections in `/sdcard/Download/parsnip_env.txt` (`bc_mode=lowmem` on 4 GB phones for **50% BC1/BC3 VRAM savings**).
> - **ARMSX2:** Install **`Parsnip_Universal_r15_ARMSX2.zip`** (`libvulkan_freedreno.so`, `ROAA` enabled).
> - **Termux / Linux (`llama.cpp`, `mpv`, `FFmpeg`, `Zink`, `ncnn`, `parsnip-probe`):**
>   ```bash
>   tar -xzf Parsnip_Termux_r15.tar.gz && cd parsnip_termux && bash install_termux.sh
>   export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/parsnip_icd.json"
>   parsnip-probe --verify && parsnip-probe --json
>   # Termux:X11 + Zink OpenGL 4.6 golden env:
>   MESA_VK_WSI_DEBUG=sw LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink glxgears
>   ```
> - **System-Wide Root (Optional — Magisk / KernelSU / APatch):** Flash **`Parsnip_Magisk_SystemWide_r15.zip`** (never modifies real `/vendor`; see Safety Warning below).

```diff
- [Other PanVK Builds] No GPU hang watchdog & global device_lost -> permanent UI freeze on bad shader
+ [Parsnip v13.0 r15]  PARSNIP_WATCHDOG_MS (8000 ms default) + per-device recovery + wgpu#8643 PASS

- [Other PanVK Builds] Per-pixel BC1-BC5 & 32bpp BC3 -> slow streaming & 4 GB RAM OOM
+ [Parsnip v13.0 r15]  Block-4x4 Turbo BC1-BC5 + lowmem BC1 & BC3 (50% VRAM saved) + 4-thread safe

- [Other PanVK Builds] 4 KiB ELF & stripped anonymous .so -> rejected on 16K Android & easy to kang
+ [Parsnip v13.0 r15]  Align 0x4000 (16 KiB) + immutable .note.parsnip + parsnip-probe --verify/--json

- [Other PanVK Builds] Global-only config & unbounded debug logs -> per-game conflicts & disk bloat
+ [Parsnip v13.0 r15]  Per-app [package.name] INI profiles + 5-path lookup + 4 MiB auto-capped log

- [Other PanVK Builds] HMI-only binary & 13 @LIBC_R (API 30) symbols crash Android 10
+ [Parsnip v13.0 r15]  Dual-Mode HMI + Khronos ICD v7, Bifrost 1.3 / Valhall 1.4, 0 @LIBC_R
```

---

## Beyond Emulators: Local AI, Termux Linux/Zink, Media & Game Engines

| Workload | Enabled Parsnip v13.0 (`r15`) Capabilities | Example Command |
|---|---|---|
| **Local AI (`llama.cpp` / `ncnn` / `Whisper`)** | Khronos ICD v7, `VK_KHR_shader_integer_dot_product`, `8-bit`/`16-bit` storage, `FP16`/`INT8`, `4095 MiB` SSBO, live `VK_EXT_memory_budget`, `coopMatrix=OFF` | `VK_ICD_FILENAMES=$PREFIX/share/vulkan/icd.d/parsnip_icd.json llama-cli -ngl 99 -m model.gguf` |
| **Termux:X11 & Linux (`Zink` OpenGL 4.6)** | `logicOp`, `dualSrcBlend`, `wideLines`, `VK_EXT_depth_clip_control`, `VK_EXT_border_color_swizzle`, `VK_EXT_image_2d_view_of_3d`, `VK_EXT_scalar_block_layout` | `MESA_VK_WSI_DEBUG=sw LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink glxgears` |
| **Media (`mpv` / `libplacebo` / `FFmpeg`)** | `VK_KHR_sampler_ycbcr_conversion`, `VK_EXT_pipeline_creation_cache_control`, `dma-buf` external memory, async pipelining | `VK_ICD_FILENAMES=... mpv --vo=gpu-next --gpu-api=vulkan video.mkv` |
| **Native Engines (`Godot 4` / `Unity` / `wgpu`)** | `wgpu#8643` workgroup atomics verified, `$TMPDIR` disk shader cache fallback, 3,000-object `#119626` teardown verified, `ROAA`, `EDS3` | Automatic via Adrenotools, Magisk, or `VK_ICD_FILENAMES` |

---

## Silicon-Verified 15-Suite Matrix (Mali-G57 MC2, MediaTek Helio G99)

All 15 suites run **unprivileged** in a clean Android environment (`env -i PATH=/system/bin:/vendor/bin`, **no `su`**, **no `LD_LIBRARY_PATH`**) against the stripped `13 MiB` `16 KiB`-aligned `vulkan.panvk_kbase.so`:

| # | Suite / Workload | Result | Measured Metric |
|---|---|---|---|
| 1 | **200-Issue Master (`r15`): `wgpu#8643`, `Flycast #1356`, `lowmem` BC3, 4-Thread BCn, Recovery** | **PASS** | `64/64` wg==`1024`, 3-subpass exact, BC3 `50.0%` saved, `256` MT ops, `VkDevice` recreate OK |
| 2 | **Immutable `.note.parsnip` + `parsnip-probe --verify` & `--json`** | **PASS** | `PROVENANCE VERIFIED` post-strip, valid JSON (`143` exts, `roaa=true`, `status=PASS`) |
| 3 | **`16 KiB` ELF + Block-4×4 Turbo BC1 (`1024×1024`) + 4-Layer Array + Mesa 27 Exts (`r14`)** | **PASS** | `Align 0x4000`, `1.56 ms` (`1024×1024` BC1), 4/4 Array layers exact |
| 4 | **100-Issue Master (`r13`): `ROAA`, `11,664 B`, `63×63`, Depth Blit, `FP16 Clamp`, `2× MSAA`** | **PASS** | `ROAA=YES`, `3969/3969` odd63, `D32 64->32=0.3750`, `BC6H<=65504`, `2x->4x` OK |
| 5 | **D3D12 `robustBufferAccess2`/`robustImageAccess2` + `lowmem` BC1 + 5× Resubmit + HUD (`r12`)** | **PASS** | OOB `0x0`/`(0,0,0,0)`, **50.0% VRAM saved** + `CopyImage`, `5/5` resubmit, `parsnip_stats.txt` OK |
| 6 | **Dual-Mode Khronos ICD v7 + Live Memory Budget + AI GEMM + Godot 3,000 (`r11`)** | **PASS** | `4096/4096` INT8/FP16 GEMM (`max_err=0.000000`), Godot teardown `+208 KiB` |
| 7 | **Per-App `[test_panvk_r10]` INI Profile Override (`r10`)** | **PASS** | Matched `[test_panvk_r10]` (`0.50 -> 3.74 GiB`), ignored `[unrelated_app]` |
| 8 | **True `dma-buf` Placed Map + `vkGetMemoryFdKHR` + Cubemap (`r9`)** | **PASS** | `req==got`, `6/6` Cubemap `LOAD_OP_LOAD`, `64 CmdBufs` |
| 9 | **Eden/Switch `8×` PushDescriptor + `vkCmdClearAttachments` (`r8`)** | **PASS** | `px0=(255,128,0,255)`, zero `SIGSEGV` |
| 10 | **200× `ResetCommandPool` OOM Trim + `TS2` + `FP16` + `RTT` (`r6`)** | **PASS** | **`+4 KiB` VmRSS**, monotonic `TS2` (`delta=56538`), `RTT` exact |
| 11 | **Vulkan 1.4.370 + `VK_EXT_robustness2` (`nullDescriptor`) (`r5`)** | **PASS** | `ssbo=0`, `tex=(0,0,0)`, `minmax` cleanly gated `v10+` |
| 12 | **`PARSNIP_SPOOF=amd` + `BCn CopyImage` + `BCn BlitImage` (`r4`)** | **PASS** | `vendorID=0x1002`, exact copy & blit |
| 13 | **Block-4×4 Turbo `BC1/BC3/BC5` + `BC6H` + `BC7` (`r3`)** | **PASS** | Bit-exact (`failures=0`) |
| 14 | **100-Frame AHB + Indirect Stress (Async) (`r2`)** | **PASS** | **`3,656.0 FPS`**, `+4 KiB` VmRSS, `0` Mali faults |
| 15 | **100-Frame AHB + Indirect Stress (Sync) + API-29 Check (`r2`)** | **PASS** | **`3,348.5 FPS`**, **`+0 KiB` VmRSS**, **0 `@LIBC_R`**, **0 `dmesg` faults** |

---

## `parsnip_env.txt` Per-App Profiles & Configuration Reference

Create `/sdcard/Download/parsnip_env.txt` (also searched in `$PARSNIP_ENV_FILE`, `$TMPDIR/parsnip_env.txt`, `./parsnip_env.txt`, `/data/local/tmp/parsnip_env.txt`). Global keys apply everywhere; optional `[package_or_process_name]` sections override only for matching apps:

```ini
# Global defaults
heap_memory_percent=0.75
watchdog_ms=8000

[com.winlator]
bc_mode=lowmem

[org.dolphinemu]
msaa2x_fallback=4x
```

| Key | Default | Description |
|---|---|---|
| `PARSNIP_HEAP_PERCENT` / `heap_memory_percent` | Auto (`0.35`/`0.50`/`0.75`) | Override `DEVICE_LOCAL` heap fraction (`0.30`–`0.90`). |
| `PARSNIP_WATCHDOG_MS` / `watchdog_ms` | `8000` | GPU hang timeout in ms (`0` = infinite). |
| `PANVK_BCN` / `bcn` | `1` | `1` enables built-in GPU `BC1–BC7` + `VK_EXT_multi_draw`; `0` bypasses. |
| `PANVK_BC_MODE` / `bc_mode` | `exact` | `exact` (`RGBA8`) or `lowmem` (`R5G6B5`/`R4G4B4A4` for `BC1`/`BC3`, **50% VRAM saved**). |
| `PARSNIP_FP16_CLAMP` / `fp16_clamp` | `0` | `1` clamps `BC6H` HDR outputs to finite `[-65504.0, +65504.0]`. |
| `PARSNIP_MSAA2X_FALLBACK` / `msaa2x_fallback` | `4x` | Safely remaps unsupported `2× MSAA` (`VK_SAMPLE_COUNT_2_BIT`) to `4x`, `1x`, or `off`. |
| `PARSNIP_HUD_STATS` / `hud_stats` | `0` | `1` writes live `gpu_load_pct`, `vram_used_mb`, `vram_budget_mb`, `submits_per_sec`. |
| `PARSNIP_ATOM_LAYOUT` / `atom_layout` | `auto` | JM atom layout override: `auto`, `mtk72`, `arm72`, `arm64`, or `kirin56`. |
| `PARSNIP_FORCE_LINEAR` / `force_linear` | `0` | `1` disables AFBC (auto-enabled on Huawei Kirin SoCs). |
| `PARSNIP_SPOOF` / `spoof` | *(unset)* | `amd`, `nvidia`, or `adreno` GPU identity spoofing. |
| `PARSNIP_SYNC_SUBMIT` / `sync` | `0` | `1` forces synchronous `poll+read` per submit (debug mode). |
| `PARSNIP_LOG` / `log` | `0` | `1` writes session diagnostics to `/sdcard/Download/parsnip_log.txt` (4 MiB cap). |

---

## Hardware Scope, Honest Limits & Magisk Safety

> [!WARNING]
> **Honest Feature Matrix, CSF Beta, `v15+` & Magisk Bootloop-Safe Notice:**
> - **Valhall Gen 1 JM (`v9`, Mali-G57 MC2):** Fully silicon-verified across all 15 suites (**0 Mali faults**). Full 200-issue breakdown in [docs/AUDIT_100_ISSUES.md](docs/AUDIT_100_ISSUES.md) and [docs/AUDIT_200_ISSUES.md](docs/AUDIT_200_ISSUES.md).
> - **CSF (`v10–v14`) Beta & `v15+`:** `v10–v14` CSF is compiled into the same `16 KiB`-aligned binary with multi-uAPI struct probing (`r32p1–r54p1`) and `v14` Tiler IR auto-OFF; awaits broader real-hardware testing on Dimensity 8000–9400 / Pixel 7–9. **Mali `v15+` (`Mali-G2-Ultra-NX`)** emits a clear diagnostic log.
> - **Magisk / KernelSU System-Wide Module Safety:** `Parsnip_Magisk_SystemWide_r15.zip` never modifies `/vendor` — it mounts systemlessly at boot. To recover if a ROM's SystemUI fails to boot, use Magisk/KernelSU Safe Mode or `adb wait-for-device shell rm -rf /data/adb/modules/parsnip_mali_vulkan`.

---

## Support & Hardware Testing Fund

Parsnip is **100% free and open-source forever** under the MIT License. Optional contributions to the **[Hardware Testing Fund](SPONSOR.md)** go strictly toward acquiring additional ARM Mali test devices (MediaTek Dimensity CSF `v10–v14`, Exynos, Tensor, Kirin, and Unisoc) for real-silicon verification — and starring the repository or submitting `parsnip-probe` reports is appreciated just as much.

---

## Credits & Upstream Attribution

Parsnip is built upon the extraordinary work of the open-source graphics community:
- **[Mesa 3D Graphics Library](https://mesa3d.org/)** — Core Vulkan runtime (`vk_runtime`), NIR compiler infrastructure, and SPIR-V tooling.
- **Panfrost & PanVK Developers ([Collabora](https://www.collabora.com/) & Contributors)** — Valhall/Bifrost compiler backend, genxml hardware descriptors, and PanVK Vulkan driver architecture.
- **Android Emulation & Local AI Community** — Real-world testing insights across Winlator, DXVK, `vkd3d-proton`, Eden, ARMSX2, Flycast, `llama.cpp`, `mpv`, `Zink`, `wgpu`, and Godot 4.

---

## License & Legal Notice

**Copyright © 2026-2027 Ammar Ashraf**

Licensed under the **MIT License** (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) for license terms and [NOTICE.md](NOTICE.md) for full authorship, third-party attributions, clean-room statement, trademark disclaimers, and warranty notice.
