<div align="center">

# Parsnip

**Complete All-Purpose Open-Source Mesa 27 PanVK Vulkan 1.4 Engine for Android `/dev/mali0` (`mali_kbase`)**

[![Vulkan 1.4.370](https://img.shields.io/badge/Vulkan-1.4.370-AC162C?style=for-the-badge&logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Mesa 27.0.0-devel](https://img.shields.io/badge/Mesa-27.0.0--devel-2B7A78?style=for-the-badge)](https://mesa3d.org/)
[![Android 10-17](https://img.shields.io/badge/Android-10--17%20arm64--v8a-3DDC84?style=for-the-badge&logo=android&logoColor=black)](#quick-install)
[![Mali v6-v14](https://img.shields.io/badge/Mali-v6--v14%20Universal-0091BD?style=for-the-badge)](#supported-processors--gpus)
[![Dual-Mode HMI+ICD](https://img.shields.io/badge/Dual--Mode-HMI%20%2B%20Khronos%20ICD-6F42C1?style=for-the-badge)](#beyond-emulators-local-ai-termux-linuxzink-media--game-engines)
[![MIT License](https://img.shields.io/badge/License-MIT-F59E0B?style=for-the-badge)](LICENSE)

</div>

> [!IMPORTANT]
> **Parsnip v10.0 (`r12`) — Complete Boss Edition** brings open-source **Mesa 27 PanVK (Vulkan 1.4.370, 141 extensions)** directly to Android 10–17 devices running stock `/dev/mali0` (`mali_kbase`) kernels — **zero root required for Emulators & Termux, zero kernel patches, zero Termux runtime dependencies**. One single **Dual-Mode** binary (`vulkan.panvk_kbase.so`) exports BOTH Android **`HMI` HAL** AND **Khronos Vulkan ICD v7** — with silicon-verified **`robustBufferAccess2` + `robustImageAccess2` + `nullDescriptor`** (D3D12 / `vkd3d-proton`), **50% VRAM-saving `PANVK_BC_MODE=lowmem`**, **MangoHud-compatible GPU/VRAM telemetry**, **`parsnip-probe` CLI**, and optional **Magisk / KernelSU / APatch systemless module**.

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

## Real-World Pitfalls vs. Parsnip v10.0 Solutions

> [!CAUTION]
> **Why stock & community Mali drivers fail across Emulators, D3D12, Local AI, Media & Game Engines:**
> 1. **Missing `robustBufferAccess2` / `robustImageAccess2` & `nullDescriptor`:** Blocks `vkd3d-proton` (D3D12) and DXVK 2.4+ out-of-bounds resource semantics.
> 2. **4 GB RAM OOM Kills on BC1 Textures:** Decoding `BC1` to 32-bit `RGBA8` doubles VRAM consumption on 4 GB phones (and competing lowmem hacks break `vkCmdCopyImage`).
> 3. **HAL-Only Android Drivers Lock Out Termux / AI / Media:** Exporting only `HMI` prevents `llama.cpp`, `mpv`, `FFmpeg libplacebo`, `Zink`, and `ncnn` from loading the driver.
> 4. **Static `VK_EXT_memory_budget` & `KHR_cooperative_matrix` Trap:** Missing live `/proc/meminfo` budget causes LMK kills; enabling cooperative matrix on Mali slows `llama.cpp` prefill by **2.4×** (`#30006`).
> 5. **Bannerlator / Winlator `"tmp"` Slash Bug & Wine `"placed remap -5"`:** `/` in `meta.json` breaks extraction; `SAME_VA` rejects arbitrary `MAP_FIXED` addresses.
> 6. **Android 10 (API 29) `@LIBC_R` Crash & CSF `err=25` (`ENOTTY`):** Mesa `<threads.h>` pulls 13 API-30+ symbols; Dimensity 8000–9200+ `r32p1–r54p1` kernels vary CSF struct sizes.
> 7. **Godot 4 Cold-Start Stalls & SurfaceFlinger `eventfd` Blackouts:** Missing Android cache fallback stalls startup 33–37s; userspace `eventfd` fails `SYNC_IOC_MERGE`.

> [!TIP]
> **Quick Install — Pick Your Platform (Zero Root for Emulators & Termux):**
> - **Adrenotools Emulators** (`Winlator`, `Cmod`, `Bannerlator`, `GameHub`, `Eden`, `Citron`, `Sudachi`, `Dolphin`, `PPSSPP`, `Azahar`): Install **`Parsnip_Universal_r12.zip`** from [Releases](../../releases). Set emulator software BCn decoding to **`None` / `Disabled`** (`PANVK_BCN=1` decodes `BC1–BC7` on GPU; set `bc_mode=lowmem` in `parsnip_env.txt` on 4 GB phones for **50% BC1 VRAM savings**).
> - **ARMSX2:** Install **`Parsnip_Universal_r12_ARMSX2.zip`** (`libvulkan_freedreno.so`).
> - **Termux / Linux (`llama.cpp`, `mpv`, `FFmpeg`, `Zink`, `ncnn`, `parsnip-probe`):**
>   ```bash
>   tar -xzf Parsnip_Termux_r12.tar.gz && cd parsnip_termux && bash install_termux.sh
>   export VK_ICD_FILENAMES="$PREFIX/share/vulkan/icd.d/parsnip_icd.json"
>   parsnip-probe
>   ```
> - **System-Wide Root (Optional — Magisk / KernelSU / APatch):** Flash **`Parsnip_Magisk_SystemWide_r12.zip`** to systemlessly overlay `/vendor/lib64/hw/vulkan.*.so` without ever modifying `/vendor` (see Safety Warning below).

```diff
- [Other PanVK Builds] robustBufferAccess2/robustImageAccess2 OFF on v9 -> vkd3d-proton D3D12 fails
+ [Parsnip v10.0 r12]  Silicon-verified robustBuf2 + robustImg2 + nullDescriptor on v9 (0 GPU faults)

- [Other PanVK Builds] BC1 always 32bpp RGBA8 (or lowmem breaks vkCmdCopyImage) -> 4 GB RAM OOM
+ [Parsnip v10.0 r12]  PANVK_BC_MODE=lowmem -> R5G6B5 (50.0% VRAM saved) + vkCmdCopyImage 100% PASS

- [Other PanVK Builds] HMI-only binary -> useless in Termux, llama.cpp, mpv, FFmpeg, Zink
+ [Parsnip v10.0 r12]  Dual-Mode Binary (HMI + Khronos ICD v7) + parsnip-probe diagnostic CLI

- [Other PanVK Builds] No Android GPU load/VRAM telemetry & static memory budget -> blind LMK kills
+ [Parsnip v10.0 r12]  Live /proc/meminfo VK_EXT_memory_budget + PARSNIP_HUD_STATS=1 telemetry

- [Other PanVK Builds] 13 @LIBC_R (API 30) symbols -> instant dlopen failure on Android 10
+ [Parsnip v10.0 r12]  C11 <threads.h> shimmed over pthread@LIBC (API 21) -> Android 10-17 clean
```

---

## Beyond Emulators: Local AI, Termux Linux/Zink, Media & Game Engines

| Workload | Enabled Parsnip v10.0 (`r12`) Capabilities | Example Command |
|---|---|---|
| **Local AI (`llama.cpp` / `ncnn` / `Whisper`)** | Khronos ICD v7, `VK_KHR_shader_integer_dot_product`, `8-bit`/`16-bit` storage, `FP16`/`INT8`, `4095 MiB` SSBO, live `VK_EXT_memory_budget`, `coopMatrix=OFF` | `VK_ICD_FILENAMES=$PREFIX/share/vulkan/icd.d/parsnip_icd.json llama-cli -ngl 99 -m model.gguf` |
| **Termux:X11 & Linux (`Zink` OpenGL 4.6)** | `logicOp`, `dualSrcBlend`, `wideLines`, `VK_EXT_line_rasterization`, `VK_EXT_provoking_vertex`, `VK_EXT_color_write_enable`, timeline `WAIT_ANY` | `MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink VK_ICD_FILENAMES=... glxgears` |
| **Media (`mpv` / `libplacebo` / `FFmpeg`)** | `VK_KHR_sampler_ycbcr_conversion`, `VK_EXT_pipeline_creation_cache_control`, `dma-buf` external memory, async pipelining | `VK_ICD_FILENAMES=... mpv --vo=gpu-next --gpu-api=vulkan video.mkv` |
| **Native Engines (`Godot 4` / `Unity`)** | `$TMPDIR` disk shader cache fallback, 3,000-object `#119626` mass-teardown verified, `robust2`, live memory budget | Automatic via Adrenotools, Magisk, or `VK_ICD_FILENAMES` |

---

## Silicon-Verified 12-Suite Matrix (Mali-G57 MC2, MediaTek Helio G99)

All 12 suites run **unprivileged** in a clean Android environment (`env -i PATH=/system/bin:/vendor/bin`, **no `su`**, **no `LD_LIBRARY_PATH`**) against the stripped `13 MiB` `vulkan.panvk_kbase.so`:

| # | Suite / Workload | Result | Measured Metric |
|---|---|---|---|
| 1 | **`robustBufferAccess2` & `robustImageAccess2` OOB Proof** | **PASS** | OOB SSBO=`0x0`, OOB `texelFetch=(0,0,0,0)`, **0 Mali faults** |
| 2 | **`PANVK_BC_MODE=lowmem` + `CopyImage` + 5× Resubmit + HUD** | **PASS** | **50.0% VRAM saved** (`262144 -> 131072 B`), `CopyImage` exact, `5/5` resubmit, `parsnip_stats.txt` OK |
| 3 | **`parsnip-probe` Zero-Dep Diagnostic CLI** | **PASS** | `8.7 KiB` binary (`libdl/libm/libc` only), full Markdown report |
| 4 | **Dual-Mode Khronos ICD v7 + Live Memory Budget** | **PASS** | `ICD v7` (`NO HMI`), `141` exts, `maxSSBO=4095 MiB`, live `0.69 GiB` budget |
| 5 | **Local AI Quantized INT8/FP16 64×64 GEMM (`dotAccSatEXT`)** | **PASS** | **`4096/4096` exact (`max_err=0.000000`)**, `coopMatrix=OFF` |
| 6 | **Godot 4 `#119626` Mass-Teardown (3,000 Objects)** | **PASS** | `VmRSS 277388 -> peak 281556 -> after 277624 KiB` (`net=+236 KiB`) |
| 7 | **Adaptive RAM-Tier Heap + `parsnip_env.txt` Override** | **PASS** | Auto `5.61 GiB` (8 GB phone) / override `0.50 -> 3.74 GiB` |
| 8 | **True `dma-buf` Placed Map + `vkGetMemoryFdKHR` + Cubemap** | **PASS** | `req==got`, `6/6` Cubemap `LOAD_OP_LOAD`, `64 CmdBufs +5.2 MiB` |
| 9 | **Eden/Switch `8×` PushDescriptor + `vkCmdClearAttachments`** | **PASS** | `px0=(255,128,0,255)`, zero `SIGSEGV` |
| 10 | **200× `ResetCommandPool` OOM Trim + `TS2` + `FP16` + `RTT`** | **PASS** | **`+4 KiB` VmRSS**, monotonic `TS2` (`delta=63000`), `nullDescriptor` PASS |
| 11 | **Built-In GPU `BC1–BC7` + `CopyImage`/`BlitImage` + Spoof** | **PASS** | Bit-exact `BC1/3/5/6H/7`, `PARSNIP_SPOOF=amd` |
| 12 | **100-Frame AHB + Indirect Stress (Async & Sync) + API-29** | **PASS** | **Async `2,209.8 FPS` / Sync `2,705.1 FPS` (`+0 KiB`)**, **0 `@LIBC_R`**, **0 `dmesg` faults** |

---

## `parsnip_env.txt` Configuration & `parsnip-probe` Reference

Create `/sdcard/Download/parsnip_env.txt` (or `/data/local/tmp/parsnip_env.txt`) with `KEY=VALUE` lines. Explicit environment variables always override file values.

| Key | Default | Description |
|---|---|---|
| `PARSNIP_HEAP_PERCENT` / `heap_memory_percent` | Auto (`0.35` / `0.50` / `0.75`) | Override `DEVICE_LOCAL` heap fraction (`0.30`–`0.90`). Auto-scales by total RAM. |
| `PANVK_BCN` / `bcn` | `1` | `1` enables built-in GPU `BC1–BC7` + `VK_EXT_multi_draw`; `0` bypasses completely. |
| `PANVK_BC_MODE` / `bc_mode` | `exact` | `exact` (32-bit `RGBA8`) or `lowmem` (`R5G6B5` for `BC1`, **50% VRAM savings** + working `CopyImage`). |
| `PARSNIP_HUD_STATS` / `hud_stats` | `0` | `1` writes live `gpu_load_pct`, `vram_used_mb`, `vram_budget_mb`, `submits_per_sec` to `parsnip_stats.txt`. |
| `PARSNIP_SPOOF` / `spoof` | *(unset)* | Set to `amd`, `nvidia`, or `adreno` to override `vendorID`, `deviceID`, and `deviceName`. |
| `PARSNIP_COOP_MATRIX` | `0` | Opt-in `1` for `VK_KHR_cooperative_matrix` on `v11+` (OFF by default for `llama.cpp` speed). |
| `PARSNIP_ATOM_LAYOUT` / `atom_layout` | `auto` | JM `base_jd_atom` layout override: `auto`, `mtk72`, `arm72`, or `arm64`. |
| `PANVK_KBASE_TILER_IR` / `tiler_ir` | `1` | `1` enables CSF Tiler OOM Incremental Rendering (`v11–v13`); `0` disables for older kernels. |
| `PARSNIP_SYNC_SUBMIT` / `sync` | `0` | `1` forces synchronous `poll+read` per submit (debugging async races). |
| `PANVK_NOAFBC` / `noafbc` | `0` | `1` disables AFBC modifiers (linear fallback for debugging game artifacts). |
| `PARSNIP_LOG` / `log` | `0` | `1` writes session diagnostics to `/sdcard/Download/parsnip_log.txt`. |

---

## Hardware Scope, Honest Feature Gates & Magisk Safety

> [!WARNING]
> **Honest Feature Matrix, CSF Beta & Magisk Bootloop-Safe Notice:**
> - **Valhall Gen 1 JM (`v9`, Mali-G57 MC2):** Fully silicon-verified across all 12 suites (**0 Mali faults**). Enabled: `robustBufferAccess2`, `robustImageAccess2`, `nullDescriptor`, `fragmentStoresAndAtomics`, `logicOp`, `dualSrcBlend`, `wideLines`, `multiDrawIndirect`, `shaderFloat16`, `shaderInt16`, `shaderInt64`, `VK_KHR_shader_integer_dot_product`, `VK_KHR_sampler_ycbcr_conversion`. Honestly `NO` on `v9` JM: `VK_EXT_fragment_shader_interlock`, `vertexPipelineStoresAndAtomics` (`v13+` HW), `fillModeNonSolid`, `shaderClipDistance`, `shaderCullDistance`, `multiViewport`, `alphaToOne`, `geometryShader` (CSF `v10+`), `VK_EXT_sampler_filter_minmax` (`v10+`), `R5G5B5A1_UNORM_PACK16` / `B5G5R5A1_UNORM_PACK16`.
> - **CSF (`v10–v14`) Beta:** Compiled into the same binary with multi-uAPI struct probing (`r32p1–r54p1`) and Tiler OOM IR; awaits broader real-hardware validation on Dimensity 8000–9400 / Pixel 7–9.
> - **Magisk / KernelSU System-Wide Module Safety:** `Parsnip_Magisk_SystemWide_r12.zip` never modifies `/vendor` — it mounts systemlessly at boot. If a ROM's SystemUI/SurfaceFlinger fails to boot with PanVK, disable or remove `/data/adb/modules/parsnip_mali_vulkan` via Magisk Safe Mode (`Volume Down` at boot), KernelSU Safe Mode, or `adb wait-for-device shell rm -rf /data/adb/modules/parsnip_mali_vulkan`.

---

## Credits & Upstream Attribution

Parsnip is built upon the extraordinary work of the open-source graphics community:
- **[Mesa 3D Graphics Library](https://mesa3d.org/)** — Core Vulkan runtime (`vk_runtime`), NIR compiler infrastructure, and SPIR-V tooling.
- **Panfrost & PanVK Developers ([Collabora](https://www.collabora.com/) & Contributors)** — Valhall/Bifrost compiler backend, genxml hardware descriptors, and PanVK Vulkan driver architecture.
- **Android Emulation & Local AI Community** — Real-world testing insights across Winlator, DXVK, `vkd3d-proton`, Eden, ARMSX2, `llama.cpp`, `mpv`, `Zink`, and Godot 4.

---

## License & Legal Notice

**Copyright © 2026 Ammar Ashraf (`playboiammav`)**

All Parsnip-authored components (`kbase_kmod.c`, `kbase_standalone_shims.c`, `panvk_bcn_builtin.c`, GLSL BCn compute shaders, `parsnip-probe`, standalone bare-metal tools, Magisk module scripts, build scripts, and patches) are licensed under the **MIT License** (`SPDX-License-Identifier: MIT`). See [LICENSE](LICENSE) for full text.

Mesa 3D upstream code retains its original MIT / Expat licenses. *ARM*, *Mali*, *Bifrost*, *Valhall*, *Immortalis*, *Vulkan*, and *Android* are trademarks of their respective owners; Parsnip is an independent open-source project and is not affiliated with or endorsed by Arm Ltd., MediaTek, Samsung, Google, or Khronos Group.
