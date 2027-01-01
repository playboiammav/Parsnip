# Parsnip — Universal Open-Source Mesa 27 Vulkan 1.4 / 1.3 Driver for Android Mali GPUs

**`Vulkan 1.4.370` (`v9–v14`) / `1.3.370` (`v6/v7`)** • **`Mesa 27.0.0-devel` (`Parsnip v14.0-r16`)** • **`Android 10–17` (`4 KiB / 16 KiB` ELF)** • **`Mali v6–v14` Universal** • **`Dual-Mode HMI + Khronos ICD`** • **`MIT License`**

> [!IMPORTANT]
> **One Zero-Dependency Binary (`vulkan.panvk_kbase.so`) for Every Mali Workload on Android 10–17 (`API 29+`):**
> - **Emulators & PC Gaming (Adrenotools `HMI` HAL):** Winlator / DXVK / `vkd3d-proton`, ARMSX2 / AetherSX2 / NetherSX2, Dolphin, Eden / Sudachi / Citron, Flycast, PPSSPP, RetroArch, Vita3K, RPCSX.
> - **DirectX Readiness (`r16`):** Full Vulkan 1.3 `*2` BCn interception (`CopyBufferToImage2`, `CopyImage2`, `BlitImage2`, `CopyImageToBuffer2`), hardware Depth / Reverse-Z (`MALI_DEPTH_STENCIL` fixed on `v9` JM), Negative-Height Viewport Y-flip, `GPL`, `mutable_descriptor_type`, `robustness2`, and `parsnip-probe --dx-report`. See [docs/DIRECTX_SUPPORT.md](docs/DIRECTX_SUPPORT.md).
> - **Local AI, Termux Desktop, Media & Native Engines (Khronos `vk_icd*`):** `llama.cpp`, `ncnn`, `Whisper`, `Real-ESRGAN`, `Zink` OpenGL 4.6 (Minecraft Java / Blender / Termux:X11), `mpv` / `libplacebo`, `FFmpeg`, `wgpu`, Godot 4, and Unity — with one-command `parsnip-run`.
> - **Immutable ELF Provenance:** Every stripped binary embeds `.note.parsnip` (`Copyright (c) 2026-2027 Ammar Ashraf`), verifiable offline with `parsnip-probe --verify`.

---

## Real-World Mali Ecosystem Pitfalls vs. Parsnip `v14.0 (r16)`

```diff
- Stock Mali / Naive PanVK: Missing textureCompressionBC & *2 copy/blit -> black textures in DXVK 2.4+ & Godot 4
+ Parsnip r16: Built-in Block-4x4 BC1-BC7 + *2 copy/blit + bufferRowLength + 1x1/2x2/3x3 tail mips + disk VkPipelineCache

- Stock Mali / Naive PanVK: 4 KiB ELF alignment -> Android 15/16/17 16 KiB kernels reject dlopen()
+ Parsnip r16: All PT_LOAD segments aligned to 0x4000 (16 KiB) with 0 @LIBC_R symbols (Android 10-17 clean)

- Stock Mali / Naive PanVK: UINT64_MAX timeline wait overflow -> spurious VK_TIMEOUT hangs in DXVK / vkd3d-proton
+ Parsnip r16: Safe int64_t / timespec clamping + PARSNIP_WATCHDOG_MS (8000 ms default) + 0-fault async pipelining

- Stock Mali / Naive PanVK: 4 GB RAM OOM kills & washed-out lowmem sRGB textures
+ Parsnip r16: PARSNIP_PROFILE=lowmem (50% BC1/BC3 VRAM saved, sRGB gamma preserved) + 250 ms cached /proc/meminfo budget

- Stock Mali / Naive PanVK: System-wide Magisk module bootloop risk on strict vendor ROMs
+ Parsnip r16: Automatic boot-counter guard (post-fs-data.sh + service.sh) auto-disables after 2 failed boots
```

---

## Quick Install

> [!TIP]
> **Zero Root Required** for Emulators (Adrenotools) and Termux (`VK_ICD_FILENAMES` / `parsnip-run`).

| Target Platform | Download Package | How to Use |
| :--- | :--- | :--- |
| **Winlator / Eden / Dolphin / Vita3K / RetroArch** | `Parsnip_Universal_r16.zip` | Import via your app's **Custom GPU Driver (Adrenotools)** manager. |
| **ARMSX2 / AetherSX2 / NetherSX2** | `Parsnip_Universal_r16_ARMSX2.zip` | Import in GPU Driver settings (`ROAA` + `ASTC` + `EDS3` enabled). |
| **Termux / Linux (`llama.cpp`, `Zink`, `mpv`, `Godot`)** | `Parsnip_Termux_r16.tar.gz` | `tar -xzf Parsnip_Termux_r16.tar.gz && ./install_termux.sh`, then run `parsnip-run vulkaninfo`, `parsnip-run zink glxgears`, `parsnip-run llama-cli ...`, or `parsnip-run probe --dx-report`. |
| **System-Wide (Magisk / KernelSU — Root)** | `Parsnip_Magisk_SystemWide_r16.zip` | Flash in Magisk/KernelSU Manager (includes automatic 2-bootloop recovery guard). |
| **Standalone Vulkan Layer (Arm Blob Users)** | `libVkLayer_mali_compat.so` | Attach on top of stock `libGLES_mali.so` for BC1–BC7 + `VK_EXT_multi_draw`. |

---

## Supported Processors & GPUs (`v6–v14` Universal)

> [!NOTE]
> One single `13 MiB` stripped binary contains compiled backends for **Bifrost (`v6/v7`)**, **Valhall JM (`v9`)**, and **Valhall / 5th-Gen CSF (`v10–v14` Beta)**, plus a generic architecture fallback so unlisted Mali IDs never blackscreen.

| Generation | Arch | Vulkan API | Example GPUs & SoCs | Verification Status |
| :--- | :--- | :--- | :--- | :--- |
| **Bifrost** | `v6 / v7` | `1.3.370` | Mali-G31, G51, G52, G71, G72, G76 (Helio G80/G85/G88/G90T, Exynos 9611/9820, Kirin 980/990, Unisoc T606/T612/T616) | Compiled + Multi-SoC `mtk72`/`arm64`/`arm72`/`kirin56` auto-probe |
| **Valhall Gen 1–2 (JM)** | `v9` | `1.4.370` | Mali-G57, G68, G77, G78 (Helio G96/G99, Dimensity 700–1300/7050, Exynos 1080/1280/1330/1380/2100, Tensor G1, Kirin 9000, Unisoc T760/T820) | **16/16 Silicon-Verified on Mali-G57 MC2 (`3,656 FPS`, 0 faults)** |
| **Valhall / 5th-Gen (CSF)** | `v10–v14` | `1.4.370` | Mali-G610, G710, Immortalis-G715, G720, G925, Mali-G1-Ultra (Dimensity 8000–9400, Tensor G2–G4) | Beta (multi-uAPI `r32p1–r54p1` probe, `v14` Tiler IR auto-OFF) |

---

## Silicon Verification Matrix (16/16 Unprivileged Clean-Env Suites — `0` Mali Faults)

Every suite runs **unprivileged (no `su`)** under `env -i PATH=/system/bin:/vendor/bin` directly on Mali-G57 MC2 (`mt6789`, `mali_kbase 11.0`):

| # | Suite | What It Verifies on Real Silicon | Result |
| :--- | :--- | :--- | :--- |
| 1 | `test_panvk_r16_dx_master` | Vulkan 1.3 `*2` BCn (`bufferRowLength=16`, `1×1`/`2×2`/`3×3` tail mips), `lowmem` sRGB bypass, Neg-Height Viewport + Reverse-Z (`D32_SFLOAT`), `subgroupAdd=136`, 3-stage Compute RAW chain, `UINT64_MAX` timeline wait, 250 ms `meminfo` cache (`0.100 ms`/100x), `profile=compat`, `peak_vram_mb` / `max_submit_ms`, disk BCn cache (`59 KiB`) | **PASS** |
| 2 | `test_panvk_r15_master200` | `wgpu#8643` (`64/64` == `1024`), `Flycast#1356` 3-subpass, `BC3 lowmem` (`50.0%` VRAM saved), 4-thread concurrent BCn (`256` ops), device recreate | **PASS** |
| 3 | `parsnip-probe` | `--verify` (`.note.parsnip`), `--json` telemetry, `--dx-report` DirectX matrix | **PASS** |
| 4 | `test_panvk_r14_turbo16k` | `PT_LOAD Align=0x4000`, `1024×1024` Block-4×4 BC1 (`1.56 ms`), 4-layer array | **PASS** |
| 5 | `test_panvk_r13_master100` | `ROAA`, `ASTC`, `EDS3`, `dynUnused`, `11,664 B` alloc, `63×63` copy, `D32 64->32`, `BC6H+FP16_CLAMP`, `2x->4x MSAA` | **PASS** |
| 6 | `test_panvk_r12_boss` | OOB `robustBufferAccess2`/`robustImageAccess2`, 5x resubmit, `BC1 lowmem` + `CopyImage`, `HUD_STATS` | **PASS** |
| 7 | `test_panvk_r11_allpurpose` | Khronos ICD v7, `4096/4096` INT8/FP16 GEMM (`max_err=0.000000`), Godot 3,000-object teardown | **PASS** |
| 8 | `test_panvk_r10_universal` | Per-app `[package.name]` INI profile override (`0.50` vs global `0.75`) | **PASS** |
| 9–14 | `r9` / `r8` / `r6` / `r5` / `r4` / `r3` | `dma-buf` placed map, multi-SoC probe, `TS2` query, Vulkan 1.4, `PARSNIP_SPOOF=amd`, full BC1–BC7 (`failures=0`) | **PASS** |
| 15–16 | `test_panvk_r2_stress` (Async / Sync) | Multi-frame AHB stress: **`3,656.0 FPS`** Async (`+4 KiB`), **`3,348.5 FPS`** Sync (`+0 KiB`), **`0` `dmesg` faults** | **PASS** |

---

## Configuration (`parsnip_env.txt` & One-Line `PARSNIP_PROFILE`)

Place `parsnip_env.txt` in `/sdcard/Download/parsnip_env.txt` (or `$TMPDIR`, `./`, `/data/local/tmp/`, or `PARSNIP_ENV_FILE`). Unrecognized keys are logged as warnings in `parsnip_log.txt`:

```ini
# One-line preset: performance | balanced | lowmem | compat
profile=balanced

[com.winlator]
profile=compat
spoof=amd
hud_stats=1

[com.android.lowram_game]
profile=lowmem
```

| Env Var / `parsnip_env.txt` Key | Default | Description |
| :--- | :--- | :--- |
| `PARSNIP_PROFILE` / `profile` | `balanced` | One-line preset: `lowmem` (`bc_mode=lowmem`, `heap=0.50`), `compat` (`fp16_clamp=1`, `msaa2x=4x`, `watchdog_ms=12000`), `performance`, `balanced`. |
| `PANVK_BC_MODE` / `bc_mode` | `exact` | `lowmem` saves 50% VRAM on `BC1`/`BC3` UNORM while automatically preserving `*_SRGB` gamma accuracy. |
| `PARSNIP_WATCHDOG_MS` / `watchdog_ms` | `8000` | GPU hang watchdog timeout in ms (`0` = infinite). |
| `PARSNIP_HEAP_PERCENT` / `heap_memory_percent` | `auto` | Fraction of total RAM exposed as `DEVICE_LOCAL` heap (e.g. `0.50`, `0.75`). |
| `PARSNIP_FP16_CLAMP` / `fp16_clamp` | `0` | `1` clamps `BC6H` HDR outputs to finite `[-65504.0, +65504.0]`. |
| `PARSNIP_MSAA2X_FALLBACK` / `msaa2x_fallback` | `4x` | Safely remaps unsupported `2× MSAA` to `4x`, `1x`, or `off`. |
| `PARSNIP_HUD_STATS` / `hud_stats` | `0` | `1` writes `gpu_load_pct`, `vram_used_mb`, `peak_vram_mb`, `vram_budget_mb`, `submits_per_sec`, `max_submit_ms`. |
| `PARSNIP_ATOM_LAYOUT` / `atom_layout` | `auto` | JM atom layout override: `auto`, `mtk72`, `arm72`, `arm64`, or `kirin56`. |
| `PARSNIP_SPOOF` / `spoof` | *(unset)* | `amd`, `nvidia`, or `adreno` GPU identity spoofing. |
| `PARSNIP_LOG` / `log` | `0` | `1` writes session diagnostics & unknown-key warnings to `/sdcard/Download/parsnip_log.txt` (4 MiB cap). |

---

## Documentation, Honest Limits & Safety

> [!WARNING]
> **Honest Limits & Magisk Safety:**
> - **DirectX Matrix:** Full candid breakdown of `D3D8/9/10/11/12` across `v6/v7`, `v9`, and `v10–v14` in [docs/DIRECTX_SUPPORT.md](docs/DIRECTX_SUPPORT.md).
> - **300-Issue Audit:** Complete audit trail in [docs/AUDIT_100_ISSUES.md](docs/AUDIT_100_ISSUES.md), [docs/AUDIT_200_ISSUES.md](docs/AUDIT_200_ISSUES.md), and [docs/AUDIT_300_ISSUES.md](docs/AUDIT_300_ISSUES.md), plus [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
> - **Magisk / KernelSU Auto-Bootloop Guard:** `Parsnip_Magisk_SystemWide_r16.zip` mounts systemlessly (never modifies `/vendor`) and automatically creates `$MODDIR/disable` if 2 consecutive boots fail to reach `sys.boot_completed=1`.

> [!CAUTION]
> **Provenance & Unofficial Builds:** Official releases are published exclusively on `https://github.com/playboiammav/Parsnip`. Verify any binary offline with `parsnip-probe --verify vulkan.panvk_kbase.so` and check `release/SHA256SUMS.txt`.

---

## Support & Hardware Testing Fund

Parsnip is **100% free and open-source forever** under the MIT License. Optional contributions to the **[Hardware Testing Fund](SPONSOR.md)** go strictly toward acquiring additional ARM Mali test devices (MediaTek Dimensity CSF `v10–v14`, Exynos, Tensor, Kirin, and Unisoc) for real-silicon verification — and starring the repository or submitting `parsnip-probe` reports is appreciated just as much.

---

## Credits & License

Built on **[Mesa 3D](https://mesa3d.org/)** and the **Panfrost / PanVK** compiler & driver stack by **[Collabora](https://www.collabora.com/)** and upstream contributors.

**Copyright © 2026-2027 Ammar Ashraf**

Licensed under the **MIT License** (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).
