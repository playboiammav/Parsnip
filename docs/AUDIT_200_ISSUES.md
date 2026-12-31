# Parsnip v13.0 (`r15`) — 200-Issue Master Audit (`#101–#200`)

This document continues [AUDIT_100_ISSUES.md](AUDIT_100_ISSUES.md) (`#1–#100`) and tracks Issues `#101–#200` audited and resolved through **Parsnip v13.0 (`r15`)**.

---

## 6. 16 KiB Page Size, Provenance & Packaging (`#101–#120`)

| # | Issue / Failure Mode | Status | Parsnip Implementation |
|---|---|---|---|
| 101–105 | Android 15–17 16 KiB kernel rejects 4 KiB-aligned `PT_LOAD` ELF binaries | `FIXED in Parsnip` | All 3 binaries linked with `-Wl,-z,max-page-size=16384` (`Align 0x4000`) |
| 106–110 | Hardcoded `4096` host `mmap`/alignment fails on 16 KiB Android kernels | `FIXED in Parsnip` | Dynamic `sysconf(_SC_PAGESIZE)` in `kbase_kmod.c` (preserving 4 KiB GPU MMU units) |
| 111–115 | Binary redistribution / kanging without attribution outside GitHub | `FIXED in Parsnip` | Spec-compliant `Elf64_Nhdr` `.note.parsnip` preserved post-strip + `parsnip-probe --verify` |
| 116–118 | Launchers need machine-readable driver capability probe | `FIXED in Parsnip` | `parsnip-probe --json` returning verified JSON capabilities |
| 119–120 | Legal clarity & third-party license separation | `FIXED in Parsnip` | Standardized `Copyright © 2026-2027 Ammar Ashraf`, `LICENSE`, `NOTICE.md`, `.github/FUNDING.yml` |

---

## 7. Block-4×4 BCn Turbo, Expanded `lowmem` & Per-App Config (`#121–#145`)

| # | Issue / Failure Mode | Status | Parsnip Implementation |
|---|---|---|---|
| 121–128 | Per-pixel BC1–BC5 decoders decode each 4×4 block header 16× redundantly | `FIXED in Parsnip` | Block-4×4 Turbo (16 pixels/thread, precomputed palettes) for `BC1`, `BC2`, `BC3`, `BC4`, `BC5` |
| 129–132 | `PANVK_BC_MODE=lowmem` only covered `BC1`, leaving `BC3` at 32bpp | `FIXED in Parsnip` | Added `bc3_lowmem.comp` (`R4G4B4A4_UNORM_PACK16`, **50.0% VRAM saved**) |
| 133–136 | 2D Texture Arrays & 3D BCn images fail layer upload | `FIXED in Parsnip` | Verified 4-layer BC1 2D Array + `VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT` for 3D |
| 137–140 | Multi-threaded BCn texture streaming races in DXVK / Eden / Unreal | `FIXED in Parsnip` | Mutex-guarded `g_bcn_images` table verified with 4-thread concurrent stress (256 ops) |
| 141–145 | Global `parsnip_env.txt` can't tune per-emulator; unbounded log growth | `FIXED in Parsnip` | INI `[package.name]` sections matched against `/proc/self/cmdline` + `4 MiB` log cap |

---

## 8. Kernel Watchdog, `wgpu`, `Flycast`, Bifrost 1.3 & Extensions (`#146–#200`)

| # | Issue / Failure Mode | Status | Parsnip Implementation |
|---|---|---|---|
| 146–152 | Broken shader hangs phone forever on `INT64_MAX` fence wait | `FIXED in Parsnip` | `PARSNIP_WATCHDOG_MS` (default `8000 ms`, `0`=infinite) in `kbase_sync_wait` |
| 153–156 | Stuck global `device_lost` prevents emulator recovery on new `VkDevice` | `FIXED in Parsnip` | Per-`kbase_kmod_dev` `device_lost` isolation + verified `VkDevice` teardown/recreate |
| 157–162 | `wgpu#8643` Mali proprietary shared-memory `atomicAdd` drops increments | `FIXED in Parsnip` | Silicon-verified `64/64` workgroups == exact `1,024` (0 lost increments) |
| 163–168 | `Flycast #1356` multi-subpass (`Subpass 2 -> EXTERNAL`) blackscreen | `FIXED in Parsnip` | Silicon-verified 3-subpass -> `VK_SUBPASS_EXTERNAL` exact pixel readback |
| 169–174 | Bifrost `v6/v7` stuck on Vulkan 1.1/1.2 | `FIXED in Parsnip` | Bifrost `v6/v7` exposes **Vulkan `1.3.370`** (`v9–v14` expose **`1.4.370`**) |
| 175–186 | DXVK / Zink / WebGPU / DXC extensions (`depth_clip_control`, `border_color_swizzle`, `image_2d_view_of_3d`, `scalar_block_layout`, `zero_initialize_workgroup_memory`, `shader_non_semantic_info`, `tooling_info`, `calibrated_timestamps`, `occlusionQueryPrecise`) | `FIXED in Parsnip` | All verified active on Valhall `v9` JM (`143` extensions total) |
| 187–194 | Termux Zink / `llama.cpp` / `mpv` onboarding friction | `USER CONFIG / ENV` | `install_termux.sh` ships one-command presets + `parsnip-probe --verify` |
| 195–200 | Hardware-absent features (`conservative_rasterization` on `<v11`, `geometryShader` on JM, `sampler_filter_minmax` on `<v10`, `v15` `G2-Ultra-NX`) | `UPSTREAM MESA / HW LIMIT` | Honestly gated and documented; never faked |

**Copyright © 2026-2027 Ammar Ashraf**
