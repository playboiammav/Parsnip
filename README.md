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
| **Adrenotools Emulators** (Winlator, Eden, Dolphin, Vita3K, RetroArch) | `Parsnip_Universal_r17.zip` | Import via the emulator's Custom GPU Driver manager. Set wrapper BCn decompression to **None** (`BCn = none`). |
| **ARMSX2 / AetherSX2 / NetherSX2** | `Parsnip_Universal_r17_ARMSX2.zip` | Import via GPU Driver settings. |
| **Termux / Linux Userspace** (`llama.cpp`, `Zink`, `mpv`, `vulkaninfo`) | `Parsnip_Termux_r17.tar.gz` | Extract and run `./install_termux.sh`, then invoke via `parsnip-run <cmd>`, `parsnip-run zink <cmd>`, or `parsnip-run probe --dx-report`. |
| **Magisk / KernelSU (Optional, Root)** | `Parsnip_Magisk_SystemWide_r17.zip` | Flash in Magisk/KernelSU Manager. Includes a 2-bootloop auto-disable guard. |
| **Standalone Layer (Arm Blob Users)** | `libVkLayer_mali_compat.so` | Optional Vulkan layer adding GPU BC1–BC7 and `VK_EXT_multi_draw` on top of stock `libGLES_mali.so`. |

---

## Supported Devices & SoCs

> [!NOTE]
> **Supported Mali SoCs by Vendor (Honest Verification Status):**
> - **MediaTek:** Helio G80/G85/G88/G90T/G95/G96/G99/G100 (`Mali-G52`, `G76`, `G57 MC2` — **Helio G99 / Mali-G57 MC2 is Silicon-Verified**), Dimensity 700–1200/6020/7050 (`G57/G68/G77`, mock-tested), Dimensity 8000–9500 (`G610/G615/G710/G715/G720/G925/G1-Ultra`, CSF experimental / mock-tested).
> - **Samsung Exynos (Mali models only; Xclipse excluded):** Exynos 9611 (`G72`), 9820/9825 (`G76`), 990/1080/1280/1330/1380/2100 (`G68/G77/G78`, mock-tested — community probes needed).
> - **Google Tensor:** Tensor G1 (`G78`, mock-tested), Tensor G2/G3/G4 (`G710/G715`, CSF experimental / mock-tested).
> - **Huawei Kirin:** Kirin 810/820 (`G52/G57`), Kirin 970/980/990 (`G72/G76` with `kirin56` atom layout & linear fallback), Kirin 9000 (`G78`, community probes needed).
> - **Unisoc & Rockchip:** Unisoc T606/T610/T612/T616/T618/T760/T820 (`G52/G57`), Rockchip RK3568/RK3588 (`G52/G610` on Android `mali_kbase`).
>
> **Unsupported:** Mali `v15+`, Samsung Exynos Xclipse (AMD RDNA). If you test an unverified SoC, run `parsnip-probe --dump-kbase` (works even if Vulkan init fails) and open a **Device Compatibility & Probe Report** issue.

---

## Engineering Problems Addressed & Implemented Solutions

> [!CAUTION]
> **Known Mali & Android Driver Problems Addressed:**
> - Stock vendor Mali drivers lack modern Vulkan 1.4 extensions (`GPL`, `robustness2`, `mutable_descriptor_type`, `ROAA`, `EDS3`) and omit hardware `BC1–BC7` texture decompression (`textureCompressionBC = VK_FALSE`).
> - Android 15–17 16 KiB page-size kernels reject `dlopen()` on 4 KiB-aligned `.so` binaries; Android 10–11 loaders fail on `@LIBC_R` symbols introduced by newer NDK targets.
> - Real-world rendering and compute failures: `wgpu#8643` shared-memory atomics, Flycast `#1356` multi-subpass chains, `D32_SFLOAT` AFBC depth-blit zeroing, `v9` JM hardcoded `MALI_DEPTH_STENCIL` breaking 3D Z-buffering / Reverse-Z, and `llama.cpp #30006` cooperative-matrix prefill regressions.
> - Vulkan 1.3 `*2` copy/blit commands (`CopyBufferToImage2`, `CopyImage2`, `BlitImage2`, `CopyImageToBuffer2`) bypassing BCn hooks, plus skewed/corrupted textures from padded `bufferRowLength`/`bufferImageHeight` and `1x1`/`2x2`/`3x3` tail mips.
> - Sync and stability hazards: infinite GPU waits freezing UI, `UINT64_MAX` timeline semaphore timeout overflow causing spurious `VK_TIMEOUT`, CSF `panthor_kmod` `container_of` pointer crashes on `kbase_kmod_dev`, Kirin 56-byte atom / AFBC scramble / `TS=0` quirks, and 4 GB RAM OOM kills from unbounded command pools and static memory budgets.

> [!TIP]
> **Implemented Solutions in Parsnip (`v14.1-r17`):**
> - **Standalone `mali_kbase` JM+CSF backend (`kbase_kmod.c`):** Dual `VERSION_CHECK` / `VERSION_CHECK_CSF` negotiation, 64-bit `ARCH_ID` parsing, multi-SoC JM atom probing (`mtk72`, `arm72`, `arm64`, `kirin56`), `MEM_ALLOC_EX` 56B/72B fallback, `ENOTTY`/`EINVAL` CSF probing (`r32p1–r54p1`), guarded `panthor_kmod_*` CSF helpers, `UINT64_MAX` timeout clamping, `PARSNIP_WATCHDOG_MS` (`8000 ms` default), and automatic `parsnip_kbase_dump.txt` on init failure.
> - **Dual-Mode 16 KiB-Aligned Binary:** Exports both Android `HMI` HAL and Khronos ICD v7, `PT_LOAD Align=0x4000`, `0` `@LIBC_R` symbols, 8 stock `/system/lib64/` `NEEDED` libs, empty `RPATH`, and immutable `.note.parsnip` provenance.
> - **Built-in Block-4x4 GPU BC1–BC7 Engine (`panvk_bcn_builtin.c`):** Full Vulkan 1.3 `*2` copy/blit interception, padded `bufferRowLength`/`bufferImageHeight`, `1x1`/`2x2`/`3x3` tail-mip bounds checks, `lowmem` `sRGB`-safe 16-bpp backing (50% VRAM saved on BC1/BC3 UNORM), depth-only `D32_SFLOAT` blit, `PARSNIP_FP16_CLAMP`, `PARSNIP_MSAA2X_FALLBACK`, and persistent disk `VkPipelineCache`.
> - **Hardware Depth, Memory & Diagnostics:** Wired dynamic `vk_depth_stencil_state` into `v9` JM `MALI_DEPTH_STENCIL`, 250 ms TTL-cached live `/proc/meminfo` `VK_EXT_memory_budget`, command-pool auto-trim, per-app `[package.name]` INI + `PARSNIP_PROFILE` presets, `parsnip-probe` (`--verify`, `--json`, `--dx-report`, `--dump-kbase`), `parsnip-run`, and a 2-bootloop Magisk auto-disable guard.

---

## Configuration (`parsnip_env.txt`)

Place `parsnip_env.txt` in `/sdcard/Download/parsnip_env.txt`, `$TMPDIR`, `./`, `/data/local/tmp/`, or set `PARSNIP_ENV_FILE`. Per-app `[package.name]` sections override global keys; unknown keys are logged in `parsnip_log.txt`.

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
| `bc_mode` / `PANVK_BC_MODE` | `exact` | `lowmem` uses 16-bpp backing for BC1/BC3 UNORM (50% VRAM saved) while keeping `*_SRGB` accurate. |
| `watchdog_ms` / `PARSNIP_WATCHDOG_MS` | `8000` | Sync wait timeout in ms (`0` disables timeout). |
| `heap_memory_percent` / `PARSNIP_HEAP_PERCENT` | `auto` | Fraction of total RAM exposed as `DEVICE_LOCAL` heap (e.g. `0.50`, `0.75`). |
| `fp16_clamp` / `PARSNIP_FP16_CLAMP` | `0` | `1` clamps BC6H HDR outputs to finite `[-65504.0, +65504.0]`. |
| `msaa2x_fallback` / `PARSNIP_MSAA2X_FALLBACK` | `4x` | Remaps unsupported `2x MSAA` to `4x`, `1x`, or `off`. |
| `hud_stats` / `PARSNIP_HUD_STATS` | `0` | `1` writes `gpu_load_pct`, `vram_used_mb`, `peak_vram_mb`, `vram_budget_mb`, `submits_per_sec`, `max_submit_ms`. |
| `atom_layout` / `PARSNIP_ATOM_LAYOUT` | `auto` | JM atom layout override: `auto`, `mtk72`, `arm72`, `arm64`, `kirin56`. |
| `spoof` / `PARSNIP_SPOOF` | *(unset)* | `amd`, `nvidia`, or `adreno` GPU identity override. |
| `log` / `PARSNIP_LOG` | `0` | `1` writes session diagnostics to `/sdcard/Download/parsnip_log.txt` (4 MiB cap). |

---

## Verification Results

All 19 unprivileged real-silicon checks on Mali-G57 MC2 (`mt6789`, `env -i PATH=/system/bin:/vendor/bin`) pass with **0 Mali kernel faults in `dmesg`** (`3,656 FPS` AHB async stress), and all 7 architectures (`v7`, `v9`, `v10`, `v11`, `v12`, `v13`, `v14`) pass instance/device init and real SPIR-V compute pipeline compilation against the stripped production binary via `libmock_mali0.so`.

<details>
<summary>View full hardware & multi-arch mock verification matrix</summary>

### Offline Multi-Architecture Mock Suite (`libmock_mali0.so` -> stripped `vulkan.panvk_kbase.so`)

| Profile | Simulated GPU | Vulkan API | Extensions | Pipeline Compile | CSF `tiler_ir` | Result |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `v7_g52` | `Mali-G52 r1 MC2` | `1.3.370` | `132` | Compiled (Bifrost) | N/A (JM) | PASS |
| `v9_g78` | `Mali-G78AE MC10` | `1.4.370` | `143` | Compiled (Valhall) | N/A (JM) | PASS |
| `v10_g610` | `Mali-G610 MC6` | `1.4.370` | `149` | Compiled (Valhall) | `1` (ON) | PASS |
| `v11_g615` | `Mali-G615 MC6` | `1.4.370` | `151` | Compiled (Valhall) | `1` (ON) | PASS |
| `v12_g720` | `Mali-G720 MC12` | `1.4.370` | `151` | Compiled (5th-Gen) | `1` (ON) | PASS |
| `v13_g925` | `Mali-G725 MC12` | `1.4.370` | `151` | Compiled (5th-Gen) | `1` (ON) | PASS |
| `v14_g1u` | `Mali-G1-Ultra MC12` | `1.4.370` | `151` | Compiled (5th-Gen) | `0` (OFF) | PASS |

### Real-Silicon Unprivileged Suites (Mali-G57 MC2, `0` `dmesg` faults)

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
> - **Magisk / KernelSU Recovery:** `Parsnip_Magisk_SystemWide_r17.zip` mounts systemlessly without touching `/vendor` and auto-creates `$MODDIR/disable` if 2 consecutive boots fail to reach `sys.boot_completed=1`. Manual fallback: Magisk/KernelSU Safe Mode or `adb wait-for-device shell rm -rf /data/adb/modules/parsnip_mali_vulkan`.

---

## Documentation, Funding & License

- **Docs:** [Changelog (`r1–r17`)](CHANGELOG.md) · [DirectX Readiness Matrix](docs/DIRECTX_SUPPORT.md) · [Architecture](docs/ARCHITECTURE.md) · [Audit #1–100](docs/AUDIT_100_ISSUES.md) · [Audit #101–200](docs/AUDIT_200_ISSUES.md) · [Audit #201–300](docs/AUDIT_300_ISSUES.md) · [Legal Notice](NOTICE.md)
- **Hardware Testing Fund:** Parsnip is MIT-licensed open-source software. Optional contributions toward acquiring additional Mali test hardware are documented in [SPONSOR.md](SPONSOR.md).
- **Credits:** Built on [Mesa 3D](https://mesa3d.org/) and the Panfrost / PanVK driver stack maintained by [Collabora](https://www.collabora.com/) and upstream contributors.

**Copyright © 2027 Ammar Ashraf**

Licensed under the MIT License (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).
