# Changelog

All notable changes to **Parsnip** are documented here in reverse-chronological order. Starting with `v0.1.0-alpha.1`, Parsnip uses SemVer pre-release versioning instead of the legacy `v14/v15 (rN)` scheme.

---

## `v0.1.0-alpha.4` (Experimental Alpha)
- **Fixed** the root cause of black-screen rendering on `v9` JM across `VK_ATTACHMENT_LOAD_OP_LOAD` multi-pass rendering, `vk_meta_blit_image2`, `vk_meta_resolve_image2`, and `vk_meta_clear_attachments`: `jm/panvk_vX_cmd_draw.c` set `cfg.flags_0.clean_fragment_write = true` in `MALLOC_VERTEX_JOB.DRAW`, causing Mali Valhall hardware to treat every draw as clean and skip tile writeback whenever `clean_tile_write_enable = false` (`LOAD_OP_LOAD`). Changing `clean_fragment_write = false` restores native `vk_meta_blit_image2` (zero compute bypass needed) and all `LOAD_OP_LOAD` passes.
- **Fixed** `v9` JM extended-FIFO vs basic-FIFO position packet mismatch in `pan_nir_lower_vs_outputs.c` (skip `VARYING_SLOT_LAYER` `PAN_VARYING_SECTION_ATTRIBS` write at `index+4` on `arch == 9`), plus `v9` instanced `base_instance` attribute offset, non-polygon culling guard, and `clear_dirty_after_draw()`.
- **Fixed** false-positive `VERSION_CHECK(JM+CSF)` crash reports in `kbase_kmod.c` (now suppressed for non-`/dev/mali*` fds and post-init `dup()` probes) and added CSF uAPI `v1/v2/v3` version negotiation + 16 KiB host-page-aligned tracking `mmap` + forward-compatible `arch_major >= 14` (`Mali-G1-Ultra`) fallback in `pan_model.c`.
- **Improved** async-signal-safe crash handler in `panvk_bcn_builtin.c` (`SA_SIGINFO`) to log `FaultAddr`, `PC`, `LR`, `Module + ELF offset` (via raw `/proc/self/maps` read, zero `malloc`), and expanded stage breadcrumbs.
- **Fixed** `Parsnip_Magisk_SystemWide_v0.1.0-alpha.4.zip` to ship a complete flashable Magisk/KernelSU/APatch module (`META-INF/com/google/android/update-binary`, `updater-script`, `module.prop`, `customize.sh` with vendor HAL auto-detection, and `post-fs-data.sh` / `service.sh` / `uninstall.sh` 2-bootloop auto-disable guard), synchronized `README.md` / `bug_report.yml`, and added `scripts/verify_release_assets.sh`.
- **Added** `tests/test_alpha4_eden_present_proof.c` (Eden-exact 2-pass non-indexed `gl_VertexIndex` `AHardwareBuffer` present proof: **134.2 FPS** `NOAFBC=0` / **105.6 FPS** `NOAFBC=1`, `100.0%` non-black) and `tests/test_alpha4_props2_stress.c` (26-struct `pNext` chain + `memoryType 1` ring + crash-offset verification).

## `v0.1.0-alpha.3` (Experimental Alpha)
- **Fixed** black-screen output on `vkCmdBlitImage` / `vkCmdBlitImage2` (affecting Android swapchain presentation in Eden and other emulators on `v9` JM where `vk_meta_blit_image2` emitted zero fragments): `panvk_bcn_builtin.c` now tracks `RGBA8`/`BGRA8` (`UNORM`/`SRGB`) images with `TRANSFER_SRC`/`TRANSFER_DST` usage and routes color blits across all Mali architectures (`v6–v14`, JM + CSF) through the GPU compute blit pipeline (`bcn_blit.comp`).
- **Fixed** descriptor type mismatch (`SAMPLED_IMAGE` -> `STORAGE_IMAGE`) in `ensure_blit_pipeline()` / `dispatch_bcn_blit()`, added flipped/negative `dstOffsets` handling, a 128-slot round-robin blit descriptor ring (eliminating descriptor pool exhaustion across long sessions), and a 256-entry per-device `VkImageView` cache cleaned up on `vkDestroyImage` / `vkDestroyDevice`.
- **Fixed** `MALLOC_VERTEX_JOB.PRIMITIVE` packing in `jm/panvk_vX_cmd_draw.c` (`v9`) to set `layer_index_enable`, `point_size_array_format`, `primitive_index_enable`, and `primitive_index_override`.
- **Added** `tests/test_alpha3_live_swapchain_render.c` (real Android Gralloc `AHardwareBuffer` 3-pass render + `vkCmdBlitImage` + 300-frame benchmark: **190.3 FPS**, `5.254 ms/frame`, `100.0%` non-black, `0` Mali kernel faults).

## `v0.1.0-alpha.2` (Pre-release)
- **Fixed** `KBASE_SEQ_RING` (`2048`) wraparound in `kbase_kmod.c` that caused repeated `8.0s` watchdog stalls (`PARSNIP_WATCHDOG_MS=8000`) once total submits exceeded `2048`; widened ring to `16384` and added a monotonic `g_completed_watermark`.
- **Fixed** `VK_EXT_memory_budget` (`panvk_physical_device.c`) and `parsnip_stats.txt` (`kbase_kmod.c`) underreporting VRAM budget on Android devices with cached background apps; expanded `kbase_bo_pool` to 22 POT + 1.5x half-step buckets (`4 KiB`–`8 MiB`) with VMA liveness re-check on hit.
- **Fixed** swapchain AFBC-vs-linear layout mismatch in `vk_android.c` (`setup_gralloc0_usage` / `GetSwapchainGrallocUsage2ANDROID` now request CPU read/write usage when `USE_IMAPPER4_METADATA_API` is absent) and fixed `v9` JM scissor 32-bit overflow, indirect-draw `first_tiler` tracking, and viewport Z bounds in `jm/panvk_vX_cmd_draw.c`.
- **Fixed** Witcher 3 Native `SIGSEGV` on `memoryType 1` (`DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT`): `panvk_AllocateMemory()` now uses direct `/dev/mali0` `SAME_VA` BOs for standard host-visible allocations (reserving `dma-buf` for exportable or `VK_EXT_map_memory_placed` allocations), initialized `kbo->dmabuf_fd = -1` before `KBASE_IOCTL_MEM_IMPORT` to prevent closing `fd 0` on import failure, and added bounds checking in `panvk_MapMemory2KHR()`.
- **Fixed** Samsung Galaxy A50 (`Exynos 9610`, `Mali-G72 MP3`, Bifrost `v6`, kernel 4.14, Android 11) crash in ARMSX2: added `BASE_MEM_COHERENT_LOCAL`-free (`0x200f`) and `EXEC_SAME_VA` (`0x2017`) fallbacks in `kbase_kmod_bo_alloc()` and `kbase_probe_atom_layout_once()` when kernel 4.14 rejects `0x280f` (`EINVAL`) or `KBASE_IOCTL_MEM_EXEC_INIT` (`ENOTTY`), and guarded `fs == NULL` in `jm/panvk_vX_cmd_draw.c` (`v6`/`v7`).
- **Added** `tests/test_alpha2_user_reports.c` (real-silicon BC1 + 32 MiB persistent `memoryType 1` ring + 2601-submit wraparound + linear Gralloc + budget suite) and `exynos9610_g72_v6_a11` strict mock profile (`17/17` mock profiles PASS).

## `v0.1.0-alpha.1` (Pre-release)
- **Fixed** `panvk_priv_bo_destroy()`, `panvk_host_copy.c`, and `panvk_image.c` calling `os_munmap()` on `kbase` `SAME_VA` BOs before `pan_kmod_bo_put()`, which caused `SIGSEGV (SEGV_MAPERR)` in `write_combined_image_sampler()` when `PARSNIP_BO_POOL=1` recycled an unmapped VMA; added `msync(..., MS_ASYNC)` VMA-liveness guard in `kbase_kmod_bo_free()`.
- **Fixed** NULL dereference in `panvk_per_arch(blend_emit_descs)` (`panvk_vX_blend.c`) when `fs == NULL` during depth-only / Z-prepass / shadow-map draws (`v6–v14`).
- **Fixed** NULL sampler dereference in `write_sampler_desc()` and `write_combined_image_sampler()` (`panvk_vX_descriptor_set.c`) when `VK_NULL_HANDLE` is passed under `VK_EXT_robustness2` (`v6–v14`).
- **Fixed** missing zero-count draw, `rasterizerDiscardEnable`, and empty/out-of-bounds scissor guards in `jm/panvk_vX_cmd_draw.c` (`v9`), plus `fs == NULL` guards in `csf/panvk_vX_cmd_draw.c` (`v10–v14`).
- **Changed** Android Scoped Storage config/log lookup to check `/sdcard/Android/data/<pkg>/files/` before `/sdcard/Download/` for `parsnip_env.txt`, `parsnip_log.txt`, `parsnip_stats.txt`, and `parsnip_crash_report.txt`.
- **Changed** BCn documentation to clarify **built-in GPU compute BC1–BC7 decoding** (mobile Mali GPUs lack fixed-function hardware BCn decoders; Parsnip decodes BC1–BC7 blocks in-driver via GPU compute shaders into uncompressed backing formats).
- **Added** `tests/test_panvk_r22_desc_pool_recycle.c`, `tests/test_panvk_engine_torture.c`, and strict mock profiles `mali_g72_v6` (`v6`) and `mali_g77_v9` (`v9`) (`16/16` mock profiles PASS).

## `v15.0.1 (r21)`
- **Fixed** ICD dispatch-table key mismatch in `panvk_bcn_builtin.c`: Android/Wine/Exagear Vulkan loaders overwrite `*(void**)handle` after `vkCreateInstance` and `vkCreateDevice`, causing `vkEnumerateDeviceExtensionProperties`, `vkGetPhysicalDeviceProperties`, and `vkCreateDevice` to fail on Mali GPUs (reported on Mali-G77 under Exagear). `InstanceData`/`DeviceData` are now keyed by handle pointer with `VkCommandBuffer -> VkDevice` tracking and active-handle fallback.
- **Fixed** crash report GPU/stage fields: `g_crash_gpu_info` is now populated on `vkGetPhysicalDeviceProperties*` and `vkCreateDevice` regardless of `PARSNIP_LOG`, and `parsnip_signal_handler` records an async-signal-safe `Stage:` marker.
- **Fixed** Windows path sanitization in `panvk_physical_device.c` (`init_shader_caches` now splits on both `/` and `\` and skips `/data/user/0/*.exe/cache`) and added `exagear`/`.exe` matching to the PC/DXVK auto-profile.
- **Added** Suite 22 (`tests/test_panvk_r21_loader_overwrite.c`) verifying GPU recognition, extension enumeration, device creation, and BC1 decode after overwriting `*(void**)` on `VkInstance`, `VkPhysicalDevice`, `VkDevice`, and `VkCommandBuffer`.

## `v15.0 (r20)`
- **Zero-Config Smart Auto-Profiles (`panvk_bcn_builtin.c`):** Reads `/proc/self/cmdline` and `/proc/meminfo` once at init (`PARSNIP_AUTO_PROFILE=1` default, `0` disables) to apply safe defaults for low-RAM devices (`<=6 GiB` -> `bc_mode=lowmem`), Switch emulators (`fp16_clamp=1`, `msaa2x_fallback=4x`), GameCube/Wii/PS2 (`msaa2x_fallback=4x`), and PC/DXVK wrappers (`heap=0.75`/`0.60`, shader cache enabled). Explicit `parsnip_env.txt` keys and env vars always override auto-profile defaults.
- **Automatic Crash & Init-Failure Report (`kbase_kmod.c`, `panvk_bcn_builtin.c`):** Automatically writes `/sdcard/Download/parsnip_crash_report.txt` (fallback `$TMPDIR`) on `/dev/mali0` init or `GET_GPUPROPS` failure with device/SoC props, kernel, page size (`4K`/`16K`), process name, raw `GPU_ID`, and failing `ioctl`/size/`errno`; adds an optional async-signal-safe crash marker handler (`PARSNIP_CRASH_REPORT=1`) that chains cleanly to pre-existing handlers.
- **BO Memory Pool Recycling (`kbase_kmod.c`):** Thread-safe power-of-2 (`4 KiB`–`4 MiB`) pool for private transient `SAME_VA` and non-exported `dma-buf` BOs (`PARSNIP_BO_POOL=1` default; `64 MiB` cap on `>6 GiB` RAM, `24 MiB` on `<=6 GiB`), with memory-pressure and `vkDeviceWaitIdle` purge + `bo_pool_hit_pct` in `PARSNIP_HUD_STATS=1`. Silicon-verified **`7.60×` speedup** (`51.36×` warm), **`97.7%` hit rate**, and `~0 KiB` VmRSS leak across 500× `64 KiB` cycles.
- **Lossless `BC4` (`R8`, `-75%` VRAM) & `BC5` (`R8G8`, `-50%` VRAM) in `exact` mode (`panvk_bcn_builtin.c`, `bcn_blit.comp`):** Upgraded `bcn_blit.comp` to universal `texture2D` (`SAMPLED_IMAGE`) so `BC4` (`R8_UNORM`/`R8_SNORM`) and `BC5` (`R8G8_UNORM`/`R8G8_SNORM`) work bit-accurately across `CopyBufferToImage`, `CopyImage`, `BlitImage`, `CopyImageToBuffer`, and `3×3` tail mips with `-75%`/`-50%` VRAM savings.
- **Auto Per-App Disk Shader Cache, Compiler Thread Cap & Present Mode (`panvk_physical_device.c`, `panvk_bcn_builtin.c`):** Auto-resolves per-app `MESA_SHADER_CACHE_DIR` (`<cache>/parsnip_shader_cache/<app>_<gpu_id>`), caps parallel compiler threads (`clamp(ncpus/2, 2, 4)`, overridable via `PARSNIP_COMPILER_THREADS`), and adds `PARSNIP_PRESENT_MODE` (`auto|fifo|mailbox|immediate` with safe FIFO fallback).
- **Suite 21 (`tests/test_panvk_r20_ux_perf.c`):** Verified all 6 features on Mali-G57 MC2 (`21/21` real-silicon suites PASS, `14/14` strict real-vendor mocks PASS, `0` Mali faults in `dmesg`).

## `v14.3 (r19)`
- **AOSP Gralloc4/5 (Android 14–17) & OEM AFBC fallbacks (`vk_android.c`, `panvk_image.c`):**
  - Sanitized `DRM_FORMAT_MOD_INVALID -> DRM_FORMAT_MOD_LINEAR` and `num_planes == 0 -> 1` in `vk_android.c` when OEM Gralloc4/5 mappers return incomplete metadata.
  - Added graceful fallback to `DRM_FORMAT_MOD_LINEAR` in `panvk_image_get_explicit_mod()` when OEM ARM Mali Gralloc AFBC modifiers include extension bits (`USM`/`BCH`) unrecognized by Mesa, avoiding `panvk_image_can_use_mod()` assertion failures.
- **MediaTek `MT6989 rothko` / `MT6985` & ARM DDK `r52p0` ABI verification (`docs/KERNEL_ABI_AUDIT.md`, `tests/libmock_mali0.c`):**
  - Confirmed 100% byte-level ioctl/struct match across `mali_avalon r44p0/r44p1` (`MT6989`) and `r51p0/r52p0` (`MEM_ALLOC_EX nr=59 64B`, `CS_QUEUE_GROUP_CREATE nr=58 112B` with zero-safe `+30/+31` optional fields, `CS_TILER_HEAP_INIT nr=48 24B`, `CS_GET_GLB_IFACE nr=51 24B`, `MEM_SYNC nr=15 32B`).
  - Added 14th strict real-vendor mock profile `mtk_mt6989_g720` (`Mali-G720 MC12`, `API 1.4.370`, `151` extensions, `14/14` PASS).
- **DirectX gate audit & live probe (`docs/DIRECTX_SUPPORT.md`, `tests/parsnip_probe.c`, `tests/test_panvk_r19_gralloc_dx.c`):**
  - Audited real `dxvk_adapter.cpp` and `vkd3d-proton/device.c` hard gates; upgraded `parsnip-probe --dx-report` to query live `VkPhysicalDeviceVulkan11/12/14Features` (`maintenance5`, `maintenance6`, `pushDescriptor`) and `VkPhysicalDeviceRobustness2FeaturesEXT`.
  - Added Suite 20 (`test_panvk_r19_gralloc_dx`): verified real Android `AHardwareBuffer` allocate -> Vulkan import -> GPU clear -> CPU lock readback and all 6 `vkd3d-proton` hard gates + `dxvk_adapter` core checks on Mali-G57 MC2 (`20/20` real-silicon suites PASS, `0` `dmesg` faults).

## `v14.2 (r18)`
- **Clean-room 24-vendor `mali_kbase` ABI audit & fixes (`kbase_kmod.c`, `parsnip_probe.c`, `docs/KERNEL_ABI_AUDIT.md`):**
  - Fixed `KBASE_IOCTL_CS_QUEUE_GROUP_CREATE` ioctl numbers and struct sizes (`nr=58` at `112B` for `r44p0–r52p0` Tensor G3/G4, Exynos 1380 `r44p0`, MediaTek Duchamp; `nr=58` at `40B` for `r34–r40`; `nr=42` at `32B` for `_1_6` `r25–r32`) with valid non-zero core masks and queue limits at offsets `0..28`.
  - Fixed `KBASE_IOCTL_CS_TILER_HEAP_INIT` (`nr=48`: `24B` `r38p1–r52p0` with `buf_desc_va` -> `16B` `_1_13` `r25–r34`, `u16 target_in_flight` at `+12`, `u8 group_id` at `+14`).
  - Fixed `KBASE_IOCTL_MEM_ALLOC_EX` (`nr=59`, `64B` standard CSF with `72B` vendor fallback).
  - Fixed hex/decimal ioctl numbers for `CS_QUEUE_REGISTER` (`36`, `16B`), `CS_QUEUE_KICK` (`37`, `8B`), `CS_QUEUE_BIND` (`39`, `16B`), `CS_QUEUE_REGISTER_EX` (`40`, `40B`), `MEM_SYNC` (`15`, `32B`), and `CS_GET_GLB_IFACE` (`51`, `24B` in `parsnip-probe --dump-kbase`).
  - Parsed `KBASE_GPUPROP_RAW_GPU_FEATURES` (`85`) into `props->gpu_features` and corrected `KBASE_GPUPROP_RAW_COHERENCY_MODE` (`60`) in `--dump-kbase`.
- **Strict 13-vendor real-ABI mock suite (`tests/libmock_mali0.c`, `tests/test_multisoc_mock.c`):** Enforced exact vendor ioctl numbers, `_IOC_SIZE()`, non-zero CSF fields, and forced `MEM_ALLOC_EX` fallback across MediaTek JM/CSF, Google Tensor G1–G4, Samsung Exynos 1380, Huawei Kirin 990, Unisoc T606, Amlogic/ChromeOS, and ARM DDK `r32p1` + 5th-Gen `v12–v14` (13/13 PASS + 19/19 real-silicon checks on Mali-G57 MC2 with 0 `dmesg` faults).

## `v14.1 (r17)`
- **CSF `v10–v14` first-boot fixes (`panthor_kmod.c`, `panvk_physical_device.c`, `kbase_kmod.c`):**
  - Guarded `panthor_kmod_get_csif_props`, `panthor_kmod_get_flush_id`, `panthor_kmod_vm_sync_*`, and `panthor_kmod_bo_*_sync_point` against `kbase_kmod_dev` casts (fixed CSF segfault on device creation).
  - Removed the `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER` gate on `v11` (`G615`/`G715`) and `v14` (`G1-Ultra`) and set `gpu_variant = 4` for `v11–v14` in `kbase_query_gpuprops()`.
  - Added 64-bit `ARCH_ID` parsing, `KBASE_IOCTL_MEM_ALLOC_EX` 56B/72B fallback, `ENOTTY`/`EINVAL` CSF probing, and automatic `parsnip_kbase_dump.txt` generation on init failure.
- **`parsnip-probe --dump-kbase`:** Direct `/dev/mali0` kernel probe that runs independently of PanVK for reporting untested SoCs.
- **Offline 7-architecture mock suite (`tests/libmock_mali0.c`, `tests/test_multisoc_mock.c`):** Verified `v7`, `v9`, `v10`, `v11`, `v12`, `v13`, and `v14` (`tiler_ir=0` default on `v14`) through instance/device creation and SPIR-V compute pipeline compilation against the stripped production binary.
- **GitHub Issue Forms & Documentation:** Added `.github/ISSUE_TEMPLATE/` (`config.yml`, `bug_report.yml`, `device_probe.yml`, `feature_request.yml`), unified copyright notices to `2027 Ammar Ashraf`, and tightened `README.md` and `SPONSOR.md`.

## `v14.0 (r16)`
- **Vulkan 1.3 `*2` BCn interception & edge cases (`panvk_bcn_builtin.c`):** Hooked `vkCmdCopyBufferToImage2`, `vkCmdCopyImage2`, `vkCmdBlitImage2`, and `vkCmdCopyImageToBuffer2` (`+KHR`), verified padded `bufferRowLength`/`bufferImageHeight`, `1x1`/`2x2`/`3x3` tail-mip bounds checks, `lowmem` `*_SRGB` gamma bypass, and persistent disk `VkPipelineCache` (`$TMPDIR/parsnip_bcn_cache_r16.bin`).
- **Hardware Depth / Reverse-Z fix on `v9` JM (`jm/panvk_vX_cmd_draw.c`):** Wired dynamic `vk_depth_stencil_state` (`depth_function`, `depth_write_enable`, `stencil_test_enable`) into `MALI_DEPTH_STENCIL`.
- **Sync & budget hardening (`kbase_kmod.c`, `panvk_physical_device.c`):** Fixed `UINT64_MAX` timeline semaphore timeout overflow, added 250 ms TTL caching for `/proc/meminfo` (`VK_EXT_memory_budget`), and added `peak_vram_mb` / `max_submit_ms` to `PARSNIP_HUD_STATS=1`.
- **Tooling & safety:** Added `PARSNIP_PROFILE=performance|balanced|lowmem|compat` (`profile=`), unknown-key warnings in `parsnip_log.txt`, `parsnip-probe --dx-report`, `parsnip-run` in Termux, 2-bootloop auto-disable guard in Magisk (`post-fs-data.sh` + `service.sh`), and `docs/DIRECTX_SUPPORT.md` + `docs/AUDIT_300_ISSUES.md`.

## `v13.0 (r15)`
- **ELF provenance:** Embedded spec-compliant `Elf64_Nhdr` `.note.parsnip` in `vulkan.panvk_kbase.so`, `libVkLayer_mali_compat.so`, and `parsnip-probe` (preserved after stripping); added `parsnip-probe --verify` and `--json`.
- **BCn & profiles:** Upgraded `BC2`/`BC3`/`BC4`/`BC5` compute shaders to Block-4x4 (16 pixels/thread), added `BC3` `lowmem` (`R4G4B4A4_UNORM_PACK16`, 50% VRAM saved), added per-app `[package.name]` INI sections in `parsnip_env.txt`, 4 MiB `parsnip_log.txt` cap, and `PARSNIP_WATCHDOG_MS` (`8000 ms` default).
- **Documentation & funding:** Added `.github/FUNDING.yml` and `docs/AUDIT_200_ISSUES.md`.

## `v12.0 (r14)`
- **Android 15–17 16 KiB page-size support:** Linked all binaries with `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384` (`PT_LOAD Align=0x4000`) and replaced hardcoded 4 KiB host page-size assumptions in `kbase_kmod.c` with `sysconf(_SC_PAGESIZE)`.
- **Block-4x4 BC1 & 2D array BCn:** Upgraded `BC1` and `BC1_LOWMEM` to 4x4 block-per-invocation with 2D array / layer support; added `NOTICE.md`.

## `v11.0 (r13)`
- **100-issue ecosystem fixes (`docs/AUDIT_100_ISSUES.md`):** Added `kirin56` 56-byte atom layout + Kirin AFBC linear fallback + `TS=0` fallback, Android 15+ `ro.vendor.arm.gralloc.no_afbc_usage_*` support, `VK_EXT_rasterization_order_attachment_access`, `VK_EXT_astc_decode_mode`, `VK_EXT_extended_dynamic_state3`, `VK_EXT_dynamic_rendering_unused_attachments`, depth-only `D32_SFLOAT` blit, `PARSNIP_FP16_CLAMP` for BC6H, and `PARSNIP_MSAA2X_FALLBACK`.

## `v10.0 (r12)`
- **D3D12 / Zink / low-RAM features:** Enabled silicon-verified `robustBufferAccess2` / `robustImageAccess2`, `logicOp`, `dualSrcBlend`, `PANVK_BC_MODE=lowmem` for BC1 (`R5G6B5`, 50% VRAM saved), `PARSNIP_HUD_STATS=1`, `parsnip-probe` CLI, and Magisk/KernelSU systemless module package.

## `v9.0 (r11)`
- **Dual-Mode binary (`HMI` + Khronos ICD):** Exported `vk_icdNegotiateLoaderICDInterfaceVersion`, `vk_icdGetInstanceProcAddr`, and `vk_icdGetPhysicalDeviceProcAddr` alongside Android `HMI`; added live `/proc/meminfo` `VK_EXT_memory_budget`, `Parsnip_Termux` bundle (`parsnip_icd.json` + `install_termux.sh`), and verified INT8/FP16 GEMM + Godot 3,000-object teardown.

## `v8.0 (r10)`
- **Android 10–17 & unknown-GPU fallback:** Added generic architecture fallback in `pan_model.c`, CSF multi-uAPI struct-size probing (`r32p1–r54p1`), API 29 target linking (`0` `@LIBC_R` symbols), and cache flush hardening after tiler/geometry jobs.

## `v7.0 (r9)`
- **Universal `v6–v14` (JM + CSF) & `dma-buf` placed map:** Compiled `v10–v14` CSF backends into the single binary, added `dma-buf`-backed `VK_EXT_map_memory_placed` + `vkGetMemoryFdKHR` export, device-shared TLS / 16 MiB command pool cap, and slash-free `meta.json` names (fixing Bannerlator/Winlator `"tmp"` bug).

## `v6.0 (r8)`
- **Multi-SoC expansion:** Completed Bifrost/Valhall model rows (`G68`/`G77`/`G78`), adaptive `MEM_EXEC_INIT` zone sizing (`16384 -> 4096 -> 2048 -> 1024` pages), imported `dma-buf` cache sync, `KBASE_IOCTL_VERSION_CHECK_CSF` detection, and dedicated ARMSX2 package.

## `v5.0 (r7)`
- **Multi-SoC atom auto-probe & dynamic heap:** Added runtime `base_jd_atom` layout probing (`mtk72`/`arm64`/`arm72`), `sysinfo()`-scaled `DEVICE_LOCAL` Vulkan heap, `parsnip_env.txt` config loader, and `PARSNIP_LOG=1` session logging.

## `v4.0 (r6)`
- **OOM & query fixes:** Added command pool auto-trim on `vkResetCommandPool`, skipped redundant CPU `memset` on zeroed `SAME_VA` BOs, implemented `CmdWriteTimestamp2` on JM, and added `PARSNIP_SPOOF` / built-in GPU compute BC1–BC3 capability checks.

## `v3.0 (r4–r5)`
- **Async pipelining & Vulkan 1.4 (`r4` Sprint 1 + `r5`):** Replaced synchronous `poll+read` per submit with a background `/dev/mali0` event-reader `pthread` (`3,656 FPS` AHB stress), fixed SurfaceFlinger `sync_fd` handoff (`*pNativeFenceFd = -1`), enabled Vulkan `1.4.370`, `VK_EXT_robustness2` (`nullDescriptor`), `VK_EXT_sampler_filter_minmax`, and compute BCn blit.

## `v2.0 (r3)`
- **All-in-one universal JM driver:** Enabled Bifrost `v6/v7` + Valhall `v9` JM in one binary, enabled Mesa disk shader cache, embedded the GPU BC1–BC7 + `VK_EXT_multi_draw` engine directly inside `vulkan.panvk_kbase.so` (removing the need for an external layer), and rebranded the repository to **Parsnip**.

## `v1.1 (r2)` *(Historical Milestone)*
- **Valhall `v9` JM completeness & stress testing:** Implemented `CmdDrawIndirect`, `CmdDrawIndexedIndirect`, and `CmdDispatchIndirect` on `v9` JM; verified multi-frame AHB stability (`3,306 FPS`) and zero memory leaks. Upgraded standalone `libVkLayer_mali_compat.so` to full GPU BC1–BC7 decompression.

## `v1.0 (r1)` *(Historical Milestone)*
- **Initial standalone PanVK-on-kbase Android HAL:** Brought up Mesa 27 PanVK directly on Android `/dev/mali0` (`mali_kbase 11.0`, Mali-G57 MC2 `v9` JM) via `kbase_kmod.c` with `HMI` HAL entrypoint, `AHardwareBuffer` / `dma-buf` import, compute + 3D graphics rendering (`CmdDraw` / `CmdDrawIndexed`), and zero Termux runtime dependencies.

---

**Copyright © 2027 Ammar Ashraf**
