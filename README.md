# Parsnip

Mesa 27 PanVK · Vulkan 1.4 / 1.3 · Android 10–17 (4K / 16K) · MIT

Parsnip is a standalone, open-source Mesa 27 PanVK Vulkan driver for Android ARM Mali GPUs that talks directly to the stock `/dev/mali0` (`mali_kbase`) kernel interface without root or a custom Linux DRM kernel. It ships as a single self-contained `vulkan.panvk_kbase.so` binary exposing both the Android `HMI` Vulkan HAL (for Adrenotools emulators) and the Khronos ICD interface (for Termux, `Zink`, `llama.cpp`, `mpv`, and native Vulkan apps).

---

## Languages & Toolchain

| Component | Languages / Tools | Scope |
| :--- | :--- | :--- |
| **Core Driver & Tools** | **C (C11 / GNU11)** | `mali_kbase` JM+CSF backend, PanVK Android shims, built-in BCn/compat engine, `libVkLayer_mali_compat`, `parsnip-probe`, `libmock_mali0`, and test suites. |
| **GPU Shaders** | **GLSL / SPIR-V** | Block-4x4 GPU compute shaders for `BC1–BC7` decompression, `lowmem` transcode, color/depth blits, and verification tests. |
| **Scripting & Packaging** | **POSIX Shell (`sh` / `bash`)** | Termux installer, `parsnip-run`, Magisk/KernelSU bootloop-guarded scripts, and build/packaging automation. |
| **Build System** | **Meson & Ninja** | Mesa 27 Android ARM64 cross-compilation and build configuration. |
| **Manifests & Forms** | **YAML & JSON** | GitHub Issue Forms, Khronos ICD / Vulkan Layer manifests, and Adrenotools `meta.json`. |

---

## Installation & Usage

| Target | Package | Setup |
| :--- | :--- | :--- |
| **Adrenotools Emulators** (Winlator, Eden, Dolphin, Vita3K, RetroArch) | `Parsnip_Universal_v0.1.0-alpha.4.zip` | Import via the emulator's Custom GPU Driver manager. Set wrapper BCn decompression to **None** (`BCn = none`). |
| **ARMSX2 / AetherSX2 / NetherSX2** | `Parsnip_Universal_v0.1.0-alpha.4_ARMSX2.zip` | Import via GPU Driver settings. |
| **Termux / Linux Userspace** (`llama.cpp`, `Zink`, `mpv`, `vulkaninfo`) | `Parsnip_Termux_v0.1.0-alpha.4.tar.gz` | Extract and run `./install_termux.sh`, then invoke via `parsnip-run <cmd>`, `parsnip-run zink <cmd>`, or `parsnip-run probe --dx-report`. |
| **Magisk / KernelSU (Optional, Root)** | `Parsnip_Magisk_SystemWide_v0.1.0-alpha.4.zip` | Flash in Magisk/KernelSU Manager. Includes a 2-bootloop auto-disable guard. |
| **Standalone Layer (Arm Blob Users)** | `libVkLayer_mali_compat.so` | Optional Vulkan layer adding GPU BC1–BC7 and `VK_EXT_multi_draw` on top of stock `libGLES_mali.so`. |

---

## Supported Devices & SoCs

> [!NOTE]
> **Supported Mali SoCs by Vendor (Honest Verification Status):**
> - **MediaTek:** Helio G80–G100 (`G52/G76/G57 MC2` — **Helio G99 / Mali-G57 MC2 is Silicon-Verified**), Dimensity 700–7050 (`G57/G68/G77`, Kernel-ABI audited & mock-tested), Dimensity 8000–9500 (`G610/G615/G710/G715/G720/G925/G1-Ultra`, CSF Kernel-ABI audited & strict-mock tested — real-silicon probes welcome).
> - **Samsung Exynos (Mali only; Xclipse excluded):** Exynos 9611/9820/9825/990/1080/1280/1330/1380/2100 (`G72/G76/G68/G77/G78`, Kernel-ABI audited & strict-mock tested — real-silicon probes welcome).
> - **Google Tensor:** Tensor G1 (`G78`, JM) and Tensor G2/G3/G4 (`G710/G715`, CSF `r38p1–r52p0` Kernel-ABI audited & strict-mock tested — real-silicon probes welcome; Tensor G5 PowerVR unsupported).
> - **Huawei Kirin:** Kirin 710/810/820/970/980/990/9000 (`G51/G52/G57/G72/G76/G78`, `kirin56` Kernel-ABI audited & strict-mock tested — real-silicon probes welcome).
> - **Unisoc, Amlogic & ChromeOS:** Unisoc T606–T820 (`G52/G57`), Amlogic (`G31/G52`), ChromeOS Bifrost, and Rockchip RK3568/RK3588 (Android `mali_kbase`).
>
> **Unsupported:** Mali `v15+`, Samsung Exynos Xclipse (AMD RDNA), Google Tensor G5 (PowerVR). If you test an unverified SoC, run `parsnip-probe --dump-kbase` (works even if Vulkan init fails) and open a **Device Compatibility & Probe Report** issue.

---

## Engineering Problems Addressed & Implemented Solutions

> [!CAUTION]
> **Known Mali & Android Driver Problems Addressed:**
> - Cross-vendor `mali_kbase` CSF/JM ABI mismatches across 24 kernel trees (`CS_QUEUE_GROUP_CREATE` `nr=58` `112B`/`40B` vs `nr=42` `32B`, `CS_TILER_HEAP_INIT` `nr=48` `24B`/`16B`, `MEM_ALLOC_EX` `nr=59` `64B`, `CS_QUEUE_*`/`MEM_SYNC`/`CS_GET_GLB_IFACE` sizes, and CSF `panthor_kmod` `container_of` pointer crashes).
> - Stock vendor Mali drivers lack modern Vulkan 1.4 extensions (`GPL`, `robustness2`, `mutable_descriptor_type`, `ROAA`, `EDS3`) and omit hardware `BC1–BC7` texture decompression (`textureCompressionBC = VK_FALSE`).
> - Android 15–17 16 KiB page-size kernels reject `dlopen()` on 4 KiB-aligned `.so` binaries; Android 10–11 loaders fail on `@LIBC_R` symbols introduced by newer NDK targets; OEM Gralloc4/5 mappers can return `DRM_FORMAT_MOD_INVALID`, `num_planes=0`, or unrecognized ARM AFBC extension bits (`USM`/`BCH`) that trigger Mesa modifier assertions.
> - Real-world rendering and compute failures: `wgpu#8643` shared-memory atomics, Flycast `#1356` multi-subpass chains, `D32_SFLOAT` AFBC depth-blit zeroing, `v9` JM hardcoded `MALI_DEPTH_STENCIL` breaking 3D Z-buffering / Reverse-Z, and `llama.cpp #30006` cooperative-matrix prefill regressions.
> - Vulkan 1.3 `*2` copy/blit commands (`CopyBufferToImage2`, `CopyImage2`, `BlitImage2`, `CopyImageToBuffer2`) bypassing BCn hooks, plus skewed/corrupted textures from padded `bufferRowLength`/`bufferImageHeight` and `1x1`/`2x2`/`3x3` tail mips.
> - Sync and stability hazards: infinite GPU waits freezing UI, `UINT64_MAX` timeline semaphore timeout overflow causing spurious `VK_TIMEOUT`, Kirin 56-byte atom / AFBC scramble / `TS=0` quirks, and 4 GB RAM OOM kills from unbounded command pools and static memory budgets.

> [!TIP]
> **Implemented Solutions in Parsnip (`v0.1.0-alpha.4`):**
> - **Clean-Room Audited `mali_kbase`, BO Pool & Gralloc4/5 Backend (`kbase_kmod.c`, `vk_android.c`, `panvk_image.c`):** Exact JM/CSF ioctl numbers and struct-size probing (`CS_QUEUE_GROUP_CREATE` `58(112B)->58(40B)->42(32B)`, `CS_TILER_HEAP_INIT` `48(24B)->48(16B)`, `MEM_ALLOC_EX` `59(64B/72B)`, `MEM_SYNC` `15(32B)`, `CS_GET_GLB_IFACE` `51(24B)` — verified through `MT6989 rothko` & ARM DDK `r52p0`), thread-safe `4 KiB–4 MiB` BO recycling pool (`97.7%` hit rate, `7.60×` speedup, VMA-liveness guarded, auto-purge on idle/low-RAM), Gralloc4/5 OEM AFBC & `DRM_FORMAT_MOD_INVALID`/`num_planes==0` linear fallback, multi-SoC JM atom probing (`mtk72`, `arm72`, `arm64`, `kirin56`), guarded `panthor_kmod_*` CSF helpers, `UINT64_MAX` timeout clamping, `PARSNIP_WATCHDOG_MS`, and automatic `parsnip_crash_report.txt` on init failure or fatal signal.
> - **Dual-Mode 16 KiB-Aligned Binary:** Exports both Android `HMI` HAL and Khronos ICD v7, `PT_LOAD Align=0x4000`, `0` `@LIBC_R` symbols, 8 stock `/system/lib64/` `NEEDED` libs, empty `RPATH`, and immutable `.note.parsnip` provenance.
> - **Built-in GPU Compute BC1–BC7 Decoding (`panvk_bcn_builtin.c`):** Mobile Mali GPUs do not include fixed-function hardware BCn decoders; Parsnip decodes BC1–BC7 blocks in-driver via GPU compute shaders into uncompressed backing formats (`R8`/`R8G8` for `BC4`/`BC5` saving 75%/50% VRAM, `RGBA8`/etc. for others) rather than transcoding to ASTC/ETC2 or falling back to CPU decoding. Includes Vulkan 1.3 `*2` copy/blit interception, universal `texture2D` blit, padded `bufferRowLength`/`bufferImageHeight`, `1x1`/`2x2`/`3x3` tail-mip bounds checks, `lowmem` `sRGB`-safe 16-bpp backing, depth-only `D32_SFLOAT` blit, `PARSNIP_FP16_CLAMP`, `PARSNIP_MSAA2X_FALLBACK`, and persistent disk `VkPipelineCache`.
> - **Cross-Arch Draw/Blend/Descriptor Guards & Diagnostics:** Safe `fs == NULL` depth-only draws, `VK_NULL_HANDLE` sampler/descriptor guards, `rasterizerDiscardEnable` / zero-count / scissor guards across `v6–v14`, Scoped Storage config/log lookup (`/sdcard/Android/data/<pkg>/files/`), auto-profiles with explicit override priority, auto per-app disk shader cache + compiler thread cap, `PARSNIP_PRESENT_MODE`, `parsnip-probe`, `parsnip-run`, and a 2-bootloop Magisk auto-disable guard.

---

## Configuration (`parsnip_env.txt`)

Place `parsnip_env.txt` in `/sdcard/Android/data/<package>/files/parsnip_env.txt` (preferred under Android Scoped Storage), `/data/user/0/<package>/cache/parsnip_env.txt`, `$TMPDIR`, `/sdcard/Download/parsnip_env.txt`, `./`, `/data/local/tmp/`, or set `PARSNIP_ENV_FILE`. Per-app `[package.name]` sections override global keys; unknown keys are logged in `parsnip_log.txt`.

```ini
profile=balanced

[com.winlator]
profile=compat
spoof=amd
hud_stats=1

[com.example.lowram]
profile=lowmem
```

| Key (`parsnip_env.txt` / Env Var) | Default | Description |
| :--- | :--- | :--- |
| `profile` / `PARSNIP_PROFILE` | `balanced` | Presets: `balanced`, `performance`, `lowmem` (`bc_mode=lowmem`, `heap=0.50`), `compat` (`fp16_clamp=1`, `msaa2x=4x`, `watchdog_ms=12000`). |
| `auto_profile` / `PARSNIP_AUTO_PROFILE` | `1` | `1` applies smart defaults by app & RAM (`<=6 GiB` -> `lowmem`, Switch/GC/PS2/PC tuning); explicit keys/env always override. `0` disables. |
| `bo_pool` / `PARSNIP_BO_POOL` | `1` | `1` recycles private `4 KiB–4 MiB` transient BOs (`64 MiB` / `24 MiB` cap, auto-purged on idle/low RAM). `0` disables. |
| `compiler_threads` / `PARSNIP_COMPILER_THREADS` | `auto` | Caps shader compiler worker threads (`clamp(ncpus/2, 2, 4)` by default) to prevent UI freezes and thermal spikes. |
| `present_mode` / `PARSNIP_PRESENT_MODE` | `auto` | Swapchain VSync override: `auto`, `fifo`, `mailbox`, or `immediate` (falls back safely to `fifo` if unsupported). |
| `crash_report` / `PARSNIP_CRASH_REPORT` | `1` | `1` writes `parsnip_crash_report.txt` on init failure and installs a chained async-signal-safe crash marker handler. `0` disables. |
| `bc_mode` / `PANVK_BC_MODE` | `exact` | `lowmem` uses 16-bpp backing for BC1/BC3 UNORM (50% VRAM saved) while keeping `*_SRGB` accurate. `BC4` (`R8`) & `BC5` (`R8G8`) are lossless in `exact` mode (`-75%`/`-50%` VRAM). |
| `watchdog_ms` / `PARSNIP_WATCHDOG_MS` | `8000` | Sync wait timeout in ms (`0` disables timeout). |
| `heap_memory_percent` / `PARSNIP_HEAP_PERCENT` | `auto` | Fraction of total RAM exposed as `DEVICE_LOCAL` heap (e.g. `0.50`, `0.75`). |
| `fp16_clamp` / `PARSNIP_FP16_CLAMP` | `0` | `1` clamps BC6H HDR outputs to finite `[-65504.0, +65504.0]`. |
| `msaa2x_fallback` / `PARSNIP_MSAA2X_FALLBACK` | `4x` | Remaps unsupported `2x MSAA` to `4x`, `1x`, or `off`. |
| `hud_stats` / `PARSNIP_HUD_STATS` | `0` | `1` writes `gpu_load_pct`, `vram_used_mb`, `peak_vram_mb`, `vram_budget_mb`, `submits_per_sec`, `max_submit_ms`, `bo_pool_hit_pct`. |
| `atom_layout` / `PARSNIP_ATOM_LAYOUT` | `auto` | JM atom layout override: `auto`, `mtk72`, `arm72`, `arm64`, `kirin56`. |
| `spoof` / `PARSNIP_SPOOF` | *(unset)* | `amd`, `nvidia`, or `adreno` GPU identity override. |
| `log` / `PARSNIP_LOG` | `0` | `1` writes session diagnostics to `/sdcard/Download/parsnip_log.txt` (4 MiB cap). |

---

## Verification Results

All 24 unprivileged real-silicon suites on Mali-G57 MC2 (`mt6789`, `env -i PATH=/system/bin:/vendor/bin`) pass with **0 Mali kernel faults in `dmesg`**, and all **16 strict real-vendor ABI mock profiles** (covering `v6`–`v14`, enforcing exact ioctl numbers, `_IOC_SIZE()`, non-zero CSF fields, and forced `MEM_ALLOC_EX` fallback) pass instance/device init and SPIR-V compute pipeline compilation against the stripped production binary via `libmock_mali0.so`.

<details>
<summary>View full 24-suite real-silicon & 16-vendor strict real-ABI mock verification matrix</summary>

### Strict 16-Vendor Real-Kernel ABI Mock Suite (`libmock_mali0.so` -> stripped `vulkan.panvk_kbase.so`)

| Profile | Enforced Real-Vendor ABI | Detected GPU & API | Pipeline Compile | CSF `tiler_ir` | Result |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `mali_g72_v6` | Bifrost `v6` JM (`0x6221`, Exynos 9810 / Kirin 970) | `Mali-G72 MC12`, `1.3.370` (`131` exts) | Compiled (Bifrost) | N/A (JM) | PASS |
| `mali_g77_v9` | Valhall `v9` JM (`0x9080`, Exynos 990 / Dimensity 1000+) | `Mali-G77 MC9`, `1.4.370` (`143` exts) | Compiled (Valhall) | N/A (JM) | PASS |
| `mtk_g57_jm` | MediaTek JM `v9` (`nr=0/1/3/5(32B)`) | `Mali-G57 MC2`, `1.4.370` (`143` exts) | Compiled (Valhall) | N/A (JM) | PASS |
| `mtk_g615_csf` | MediaTek `r44p0` CSF (`58(112B)` + `48(24B)` + forced `MEM_ALLOC_EX 59(64B)`) | `Mali-G615 MC6`, `1.4.370` (`151` exts) | Compiled (Valhall) | `1` (ON) | PASS |
| `mtk_mt6989_g720` | MediaTek Dimensity 9300+ `rothko` `r44p1/r52p0` CSF (`58(112B)` + `48(24B)` + forced `MEM_ALLOC_EX 59(64B)`) | `Mali-G720 MC12`, `1.4.370` (`151` exts) | Compiled (5th-Gen) | `1` (ON) | PASS |
| `tensor_g1_jm` | Google Tensor G1 `r32p1` JM `v9` | `Mali-G78AE MC16`, `1.4.370` (`143` exts) | Compiled (Valhall) | N/A (JM) | PASS |
| `tensor_g2_csf` | Google Tensor G2 `r38p1` CSF (`58(40B)` + `48(24B)`) | `Mali-G710 MC7`, `1.4.370` (`149` exts) | Compiled (Valhall) | `1` (ON) | PASS |
| `tensor_g4_csf` | Google Tensor G3/G4 `r47p0/r52p0` CSF (`58(112B)` + `48(24B)`) | `Mali-G715 MC7`, `1.4.370` (`151` exts) | Compiled (Valhall) | `1` (ON) | PASS |
| `exynos_1380` | Samsung Exynos 1380 `r38p1/r44p0` JM `v9` | `Mali-G68 MC5`, `1.4.370` (`143` exts) | Compiled (Valhall) | N/A (JM) | PASS |
| `kirin_990` | Huawei Kirin 990 `kirin56` JM `v7` | `Mali-G76 MC16`, `1.3.370` (`132` exts) | Compiled (Bifrost) | N/A (JM) | PASS |
| `unisoc_t606` | Unisoc UMS9230 T606 `r40p0` JM `v9` | `Mali-G57 MC1`, `1.4.370` (`143` exts) | Compiled (Valhall) | N/A (JM) | PASS |
| `amlogic_g52` | Amlogic / ChromeOS `r32p1` JM `v7` | `Mali-G52 r1 MC2`, `1.3.370` (`132` exts) | Compiled (Bifrost) | N/A (JM) | PASS |
| `arm_r32_csf` | ARM DDK `r32p1` legacy CSF (`42(32B)` `_1_6` + `48(16B)` `_1_13`) | `Mali-G610 MC6`, `1.4.370` (`149` exts) | Compiled (Valhall) | `1` (ON) | PASS |
| `arm_v12_g720` | ARM 5th-Gen `v12` CSF (`58(112B)` + `48(24B)`) | `Mali-G720 MC12`, `1.4.370` (`151` exts) | Compiled (5th-Gen) | `1` (ON) | PASS |
| `arm_v13_g925` | ARM 5th-Gen `v13` CSF (`58(112B)` + `48(24B)`) | `Mali-G725 MC12`, `1.4.370` (`151` exts) | Compiled (5th-Gen) | `1` (ON) | PASS |
| `arm_v14_g1u` | ARM 5th-Gen `v14` CSF (`58(112B)` + forced `MEM_ALLOC_EX 59(64B)`) | `Mali-G1-Ultra MC12`, `1.4.370` (`151` exts) | Compiled (5th-Gen) | `0` (OFF) | PASS |

### Real-Silicon Unprivileged Suites (Mali-G57 MC2, `0` `dmesg` faults)

- `test_panvk_engine_torture`: Depth-only (`fs == NULL`), `rasterizerDiscardEnable`, `VK_EXT_robustness2` `nullDescriptor` (incl. null sampler), sparse MRT with `VK_NULL_HANDLE` slot 0, 0-count draws, 16× pool churn — **PASS**
- `test_panvk_r22_desc_pool_recycle`: 8×256 `COMBINED_IMAGE_SAMPLER` writes across `4 KiB` page boundaries under `PARSNIP_BO_POOL=1` and `0` — **PASS**
- `test_panvk_r21_loader_overwrite`: Simulates Vulkan loader `*(void**)` dispatch-table overwrite on `VkInstance`, `VkPhysicalDevice`, `VkDevice`, and `VkCommandBuffer`; verifies Mali GPU recognition, `143` extensions, BC1 decode `(255,0,0,255)`, and `E:\Exagear\...\farcry3_d3d11.exe` auto-profile — **PASS**
- `test_panvk_r20_ux_perf`: BO Pool (`500×64 KiB`, `7.60×` speedup, `97.7%` hit rate, `+8 KiB` VmRSS delta), lossless `BC4` (`R8`, `-75.0%` VRAM) & `BC5` (`R8G8`, `-50.0%` VRAM) + `3×3` `CopyImage`/`BlitImage`, smart auto-profiles + explicit override, auto per-app shader cache + compiler thread cap (`4`), `PARSNIP_PRESENT_MODE`, and automatic `parsnip_crash_report.txt` — **PASS**
- `test_panvk_r19_gralloc_dx`: Gralloc4/5 `AHardwareBuffer` allocate -> Vulkan import -> GPU clear -> CPU lock verify (`px0/center=(255,0,255,255)`), plus all 6 `vkd3d-proton device.c` hard gates (`mirror=1 rob2=1/1/1 drawP=1 pushD=1 m5=1 m6=1`) and `dxvk_adapter` core checks — **PASS**
- `test_panvk_r16_dx_master`: `*2` BCn (`bufferRowLength=16`, `1x1`/`2x2`/`3x3` tail mips), `lowmem` sRGB bypass, Negative-Height Viewport + Reverse-Z (`D32_SFLOAT`), `subgroupAdd=136`, 3-stage Compute RAW chain, `UINT64_MAX` timeline wait, 250 ms `meminfo` cache (`0.155 ms`/100x), `profile=compat`, `peak_vram_mb`/`max_submit_ms`, disk BCn cache (`59 KiB`) — **PASS**
- `test_panvk_r15_master200`: `wgpu#8643`, `Flycast#1356`, `BC3 lowmem` (50% VRAM saved), 4-thread concurrent BCn, device recreate — **PASS**
- `parsnip-probe`: `--verify`, `--json`, `--dx-report`, `--dump-kbase` — **PASS**
- `r14`–`r2` regression suites (`16K` alignment, `ROAA`/`ASTC`/`EDS3`, OOB `robustness2`, INT8/FP16 GEMM, Godot 3,000-object teardown, per-app INI profiles, `dma-buf` placed map, `TS2`, BC1–BC7, Async `3,656 FPS` / Sync `3,348 FPS`) — **ALL PASS**

</details>

---

## Limitations & Magisk Safety

> [!WARNING]
> - **CSF (`v10–v14`) is experimental:** While init and shader compilation are verified via `libmock_mali0.so`, real-hardware CSF execution on Dimensity 8000–9500 and Tensor G2–G4 has not yet been silicon-verified.
> - **Unimplemented hardware/upstream features (not faked):** `VK_KHR_draw_indirect_count` is CSF-only (`v10+`); `shaderClipDistance`, `shaderCullDistance`, `tessellationShader`, and `VK_EXT_fragment_shader_interlock` are not supported on `v9` JM.
> - **Magisk / KernelSU Recovery:** `Parsnip_Magisk_SystemWide_v0.1.0-alpha.4.zip` mounts systemlessly without touching `/vendor` and auto-creates `$MODDIR/disable` if 2 consecutive boots fail to reach `sys.boot_completed=1`. Manual fallback: Magisk/KernelSU Safe Mode or `adb wait-for-device shell rm -rf /data/adb/modules/parsnip_mali_vulkan`.

---

## Documentation, Funding & License

- **Docs:** [Changelog](CHANGELOG.md) · [24-Tree Kernel ABI Audit](docs/KERNEL_ABI_AUDIT.md) · [DirectX Readiness Matrix](docs/DIRECTX_SUPPORT.md) · [Architecture](docs/ARCHITECTURE.md) · [Audit #1–100](docs/AUDIT_100_ISSUES.md) · [Audit #101–200](docs/AUDIT_200_ISSUES.md) · [Audit #201–300](docs/AUDIT_300_ISSUES.md) · [Legal Notice](NOTICE.md)
- **Hardware Testing Fund:** Parsnip is MIT-licensed open-source software. Optional contributions toward acquiring additional Mali test hardware are documented in [SPONSOR.md](SPONSOR.md).
- **Credits:** Built on [Mesa 3D](https://mesa3d.org/) and the Panfrost / PanVK driver stack maintained by [Collabora](https://www.collabora.com/) and upstream contributors.

**Copyright © 2027 Ammar Ashraf**

Licensed under the MIT License (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).
