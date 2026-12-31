# PanVK-Mali-Kbase Technical Architecture

This document details the low-level kernel ABI, Mesa 27 patch breakdown, and Android WSI design behind `PanVK-Mali-Kbase` (`v2.0 / r3`).

---

## 1. `mali_kbase` v11.0 Kernel IOCTL Interface (`/dev/mali0`)

Unlike upstream Linux DRM `panfrost` (`/dev/dri/renderD128`), stock Android Mali JM kernels expose `/dev/mali0` (`mali_kbase`, magic `0x80`).

| IOCTL | Request Code | Direction / Size | Purpose |
|---|---|---|---|
| `KBASE_IOCTL_VERSION_CHECK` | `0xc0048000` | `IOWR` (4 B) | Handshake `{ major=11, minor=0 }` |
| `KBASE_IOCTL_SET_FLAGS` | `0x40048001` | `IOW` (4 B) | Context init (`create_flags = 0`) |
| `KBASE_IOCTL_JOB_SUBMIT` | `0x40108002` | `IOW` (16 B) | Submit `{ addr, nr_atoms, stride=72 }` |
| `KBASE_IOCTL_GET_GPUPROPS` | `0x40108003` | `IOW` (16 B) | Stream 749-byte hardware property table (`0x90930010`) |
| `KBASE_IOCTL_MEM_ALLOC` | `0xc0208005` | `IOWR` (32 B) | Allocate `SAME_VA` (`0x280f`) or exec (`0x17`) pages |
| `KBASE_IOCTL_MEM_FREE` | `0x40088007` | `IOW` (8 B) | Free GPU VA allocation |
| `KBASE_IOCTL_MEM_EXEC_INIT` | `0x40088026` | `IOW` (8 B) | Initialize executable VA zone (`16384` pages) |
| `KBASE_IOCTL_MEM_IMPORT` | `0xc0188016` | `IOWR` (24 B) | Import Android `dma-buf` (`type = 2`, `BASE_MEM_IMPORT_TYPE_UMM`) |

### 72-Byte `base_jd_atom` Layout
- `+0x08`: `uint64_t jc` — GPU virtual address of first 64-bit Job Descriptor in chain
- `+0x10`: `uint64_t udata[2]` — User cookie returned in `read(/dev/mali0)` completion event
- `+0x30`: `uint8_t atom_number` — Non-zero rolling atom ID (`1..255`)
- `+0x31`: `uint8_t prio` — Priority (`0`)
- `+0x34`: `uint32_t core_req` — `0x0000004e` (CS/Tiler/Coherent) or `0x00000041` (`PANFROST_JD_REQ_FS`)

---

## 2. Process-Global Userspace Syncobj & Android WSI `sync_fd` Audit

### Process-Global Syncobj Table
In Mesa PanVK, `phys_dev->kmod.dev->sync_ops` (used by `vkCreateFence`, `vkCreateSemaphore`, `vkWaitForFences`) and `dev->drm_fd` (used by `panvk_queue_transfer_sync` and `DRM_IOCTL_PANFROST_SUBMIT`) operate on distinct `pan_kmod_dev` instances. `kbase_kmod.c` shares a single process-global `g_syncobjs[1024]` table guarded by `g_sync_lock` and a `CLOCK_MONOTONIC` `g_sync_cond`.

Furthermore, `pan_kmod_kbase_ioctl` dispatches DRM syncobj ioctls by `_IOC_NR(op)` (`0xBF..0xC5`, `0xCC`) rather than full `_IOC` value, ensuring compatibility with both 16-byte (`mesa/include/drm-uapi/drm.h`) and 24-byte (`libdrm/drm.h`) `struct drm_syncobj_handle` layouts (`0xc01064c1`/`0xc01864c1`).

### Android WSI `sync_fd` Audit (`vkAcquireImageANDROID` / `vkQueueSignalReleaseImageANDROID`)
- **`vk_common_AcquireImageANDROID`** (`src/vulkan/runtime/vk_android.c:498`): Imports SurfaceFlinger's `nativeFenceFd` via `VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT` (`DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE`), handled by `kbase_sync_import_fd()`.
- **`vk_common_QueueSignalReleaseImageANDROID`** (`src/vulkan/runtime/vk_android.c:595`): Submits wait semaphores via `QueueSubmit2` (which synchronously drains Mali jobs inside `kbase_submit_jc()` via `poll()` + `read()`), then exports a fence fd via `GetSemaphoreFdKHR(SYNC_FD_BIT)` -> `kbase_sync_export_fd()`.
- **Note on `eventfd` vs `sync_file`:** `kbase_sync_export_fd()` currently returns a signaled `eventfd(1)` (`EFD_CLOEXEC | EFD_NONBLOCK`), which satisfies `poll(POLLIN)` / `sync_wait()`. For future SurfaceFlinger paths that invoke `SYNC_IOC_MERGE` directly on the returned fd, returning `*pNativeFenceFd = -1` (already-signaled Android fence) from `vk_common_QueueSignalReleaseImageANDROID` when the queue is already drained is a clean zero-overhead enhancement.

---

## 3. Mesa 27 Patch Breakdown (`patches/mesa_panvk_kbase_universal_r3.patch`)

- `src/panfrost/lib/kmod/kbase_kmod.c` + `pan_kmod.{c,h}` + `meson.build`: Complete `/dev/mali0` backend.
- `src/panfrost/libpan/draw_helper.cl`: `panlib_v9_draw_indirect` & `panlib_v9_draw_indexed_indirect` OpenCL precomp kernels.
- `src/panfrost/vulkan/jm/panvk_vX_cmd_draw.c`: Valhall `v9` JM `MALLOC_VERTEX_JOB` direct, indexed, and GPU-driven indirect draw paths + `driver_set[0]` dummy sampler fix.
- `src/panfrost/vulkan/meson.build` + `panvk_macros.h` + `panvk_physical_device.c` + `panvk_vX_physical_device.c`: Universal `v6 + v7 + v9` dispatch, `multiDrawIndirect = PAN_ARCH >= 9`, and kbase `/dev/mali0` discovery.
- `src/panfrost/vulkan/panvk_image.c`: `PANVK_NOAFBC=1` runtime toggle.
- `src/vulkan/runtime/vk_android.c` + `src/panfrost/vulkan/panvk_android.c` + `src/util/u_gralloc/u_gralloc_fallback.c`: MediaTek Gralloc `fd[1]` `/dmabuf` selection, `DRM_FORMAT_MOD_LINEAR` fallback, and weak `panvk_bcn_wrap_hal_device()` hook in `vk_android_hal_open()`.

---

## v3.0 (`r4` / `r5`) Engineering Additions

### True Async Job Pipelining (`kbase_kmod.c`)
- **Background Event Reader:** Each `kbase_kmod_dev` lazily spawns `kbase_event_reader_main` (`pthread`) on first submit and tears it down cleanly via a `wakeup_efd` `eventfd` in `kbase_kmod_dev_destroy`.
- **In-Flight Atom Slots:** Up to 255 concurrent atom IDs (`1..255`) track `atom_in_flight[]` and `atom_seq[]`. `DRM_IOCTL_PANFROST_SUBMIT` submits via `KBASE_IOCTL_JOB_SUBMIT` and returns immediately without blocking on `poll`/`read`.
- **Process-Global Async Syncobj:** `HANDLE_TO_FD` / `FD_TO_HANDLE` carry pending sequence IDs across `panvk_queue_transfer_sync` so `vkWaitForFences` and semaphore waits block only when the app explicitly synchronizes. Set `PARSNIP_SYNC_SUBMIT=1` for synchronous debug mode.

### Android SurfaceFlinger `sync_fd` Fix (`vk_android.c`)
- In `vk_common_QueueSignalReleaseImageANDROID`, Parsnip drains the present queue (`QueueWaitIdle`) and returns `*pNativeFenceFd = -1` (valid already-signaled Android HAL fence) instead of exporting a userspace `eventfd` that fails SurfaceFlinger/HWComposer `SYNC_IOC_MERGE` with `ENOTTY`.

### Built-In Compute `CopyImage`/`BlitImage`, Mip Priority & Spoofing (`panvk_bcn_builtin.c`)
- Intercepts `vkCmdCopyImage{,2}` and `vkCmdBlitImage{,2}` for tracked BCn images; blits execute via an embedded GLSL 450 compute shader (`bcn_blit.comp` / `bcn_blit_spv.h`) supporting `NEAREST` and `LINEAR` filtering.
- `PARSNIP_BC_MIP_PRIORITY=1` (default) orders multi-region `vkCmdCopyBufferToImage` uploads from highest `mipLevel` downward.
- `PARSNIP_SPOOF=amd|nvidia|adreno` optionally overrides `vendorID`, `deviceID`, and `deviceName`.

### Valhall `v9` JM Vulkan 1.4.370 & `VK_EXT_robustness2` (`r5`)
- Widened `get_api_version()` to `VK_MAKE_API_VERSION(0, 1, 4, VK_HEADER_VERSION)` and enabled `VK_EXT_robustness2` (`nullDescriptor = true`) for `PAN_ARCH >= 9`, leveraging Mesa's existing Valhall `MALI_NULL_DESCRIPTOR` and `panvk_vX_nir_lower_descriptors.c` lowering.
- Silicon testing on Mali-G57 (`v9`) confirmed that `MALI_SAMPLER` bits `0:4..5` (`reduction_mode`) are ignored by Valhall Gen 1 hardware (introduced in Gen 2 / `v10`), so `VK_EXT_sampler_filter_minmax` remains honestly gated to `PAN_ARCH >= 10`.

---

## v4.0 (`r6`) Game-Ready & OOM-Proof Additions

- **Command Pool Auto-Trim (`panvk_mempool.c` / `panvk_cmd_pool.c`):** Added `panvk_bo_pool_trim(bo_pool, max_bos, max_bytes)` called automatically on `vkResetCommandPool(flags=0)` (retaining at most `2` slabs / `4 MiB` per pool, `1` slab for `tls_big_bo_pool`, and full cleanup on `RELEASE_RESOURCES_BIT`). Verified **+0 KiB VmRSS delta** across 200 consecutive `ResetCommandPool` + Dynamic Rendering cycles.
- **JM `CmdWriteTimestamp2` (`jm/panvk_vX_cmd_query.c` / `panvk_vX_query_pool.c`):** Replaced the final JM `panvk_stub()` with GPU-ordered `MALI_WRITE_VALUE_TYPE_IMMEDIATE_64` monotonic nanosecond timestamps (`timestampPeriod = 1.0f`) + availability signaling, avoiding MediaTek's unclocked `SYSTEM_TIMESTAMP` / gated `CYCLE_COUNTER` registers.
- **Valhall `v9` FP16 & Placed Memory:** Enabled `shaderFloat16` and `shaderFmaFloat16` for `PAN_ARCH >= 9` alongside already-active `shaderInt16`, `storageBuffer16BitAccess`, and `VK_EXT_map_memory_placed`.
- **Geometry Shaders (`geometryShader`):** Confirmed upstream Mesa 27's compute-emulated GS (`enable_gs_xfb` / `poly_gs_info`) is wired exclusively in `csf/panvk_vX_cmd_draw.c` (CSF queues only) and absent in `jm/`; kept honestly gated (`false`) on JM.
- **Smart Native BC1–BC3 Detection, HUD Clarity & Auto-Versioned Cache:** `panvk_bcn_builtin.c` checks real hardware `textureCompressionBC` + `SAMPLED_IMAGE_BIT` before emulating BC1–BC3 (`PARSNIP_BC_FORCE_EMU=1` override), appends ` (Parsnip)` to `deviceName` when `PARSNIP_SPOOF` is unset, sets `driverInfo` to `Mesa 27.0.0-devel (Parsnip v4.0-r6)`, and mixes `"Parsnip-v4.0-r6"` into `pipelineCacheUUID` / disk shader cache keys.

---

## v5.0 (`r7`) Multi-SoC, Dynamic Heap & Config Additions

- **Multi-SoC `base_jd_atom` Auto-Probe (`kbase_kmod.c`):** Lazily probes `mtk72` (`stride=72`, `jc@+0x08`, `anum@+0x30`, `core_req@+0x34`), `arm72` (`stride=72`, `jc@+0x00`), and `arm64` (`stride=64`, `jc@+0x00`) using a 1-page `SAME_VA` `WRITE_VALUE_ZERO` probe atom and caches the verified layout process-wide (`PARSNIP_ATOM_LAYOUT=auto|mtk72|arm72|arm64`).
- **Fault Propagation & Clean Teardown (`kbase_kmod.c`):** Async event reader logs any `ev_code != 1` fault to `parsnip_log.txt` while still signaling waiters to prevent deadlocks; `kbase_kmod_dev_destroy` drains in-flight atoms (up to 250 ms) before stopping the reader thread.
- **Placed-Memory Safe Guard (`kbase_kmod.c`):** `kbase_kmod_bo_mmap` safely handles `MAP_FIXED` requests for `VK_EXT_map_memory_placed` without crashing on address mismatches.
- **Dynamic Phone-RAM-Scaled GPU Heap (`panvk_physical_device.c`):** Uses `sysinfo()` total RAM × `PARSNIP_HEAP_PERCENT` (default `0.75`, clamped `[0.30, 0.90]`) — reporting `5.61 GiB` on 8 GB phones (`3.74 GiB` at `0.50`).
- **Auto-Config & Diagnostic Logger (`panvk_bcn_builtin.c`):** Loads `/sdcard/Download/parsnip_env.txt` (fallback `/data/local/tmp/parsnip_env.txt`) early in `vk_android_hal_open` with `setenv(..., 0)` so explicit emulator env vars take precedence, and writes clean session diagnostics when `PARSNIP_LOG=1`.

---

## v6.0 (`r8`) Multi-SoC Edition Additions

- **Complete Valhall `v9` GPU Model Table (`pan_model.c`):** Added missing `Mali-G77` (`9, 0, 0`), `Mali-G78` (`9, 2, 1`), and `Mali-G78AE` (`9, 2, 2`) entries alongside `G57`, `G68`, and all Bifrost `v6/v7` models (`G31`, `G51`, `G52`, `G71`, `G72`, `G76`).
- **Adaptive `EXEC_VA` Zone & CSF Kernel Detection (`kbase_kmod.c`):** Probes `KBASE_IOCTL_MEM_EXEC_INIT` with graceful fallback (`16384 -> 4096 -> 2048 -> 1024` pages) for strict Samsung Exynos / Android 16 kernels, and probes `KBASE_IOCTL_VERSION_CHECK_CSF` (`0xc0048034`) to emit a clear diagnostic on `v10–v14` CSF devices instead of failing silently.
- **Imported `dma-buf` Cache Sync (`kbase_kmod.c`):** Issues `DMA_BUF_IOCTL_SYNC` (`START|RW` + `END|RW`) on imported `dma-buf` fds to prevent 32-bit DXVK horizontal dash cache artifacts.
- **Cross-SoC Gralloc `pick_dmabuf_fd()` (`vk_android.c` / `panvk_android.c`):** Explicitly skips `gralloc_extra`, `memfd`, `ashmem`, and `sync_file` fds during fallback scanning across Exynos, Tensor, Kirin, Unisoc, and MediaTek ROMs.
- **ARMSX2 Convention Packaging:** Ships `Parsnip_Universal_r8_ARMSX2.zip` with `libvulkan_freedreno.so` at root and matching `meta.json`.

---

## v7.0 (`r9`) True Universal `v6–v14` (JM + CSF) & `dma-buf` Placed-Memory Additions

- **Universal `v6–v14` Build (`meson.build` / `panvk_macros.h` / `panvk_physical_device.c`):** Compiled all 8 Mali architectures (`v6, v7, v9` JM + `v10, v11, v12, v13, v14` CSF) into a single `13 MiB` stripped zero-dependency Android HAL binary (`NEEDED`: 8 stock `/system/lib64/` libs only).
- **True `dma-buf`-Backed Placed Memory & Export (`kbase_kmod.c` / `panvk_device_memory.c`):** Allocates host-visible / exportable `VkDeviceMemory` from `/dev/dma_heap/system-uncached` (fallback `system`), imports via `KBASE_IOCTL_MEM_IMPORT` with `PROT_NONE` `SAME_VA` GPU address reservation, maps `kbo->dmabuf_fd` at offset `0` for both regular and `MAP_FIXED` (`VK_EXT_map_memory_placed`) CPU access, and implements `kbase_kmod_bo_export()` (`dup(dmabuf_fd)`) for native `vkGetMemoryFdKHR`.
- **`kbase_csf` Backend (`kbase_kmod.c`):** Auto-detects CSF kernels via `KBASE_IOCTL_VERSION_CHECK_CSF` (`0xc0048034`) and translates all 6 Panthor CSF IOCTLs (`GROUP_CREATE/DESTROY/GET_STATE/SUBMIT`, `TILER_HEAP_CREATE/DESTROY`) with `PANVK_KBASE_TILER_IR=0` support.
- **Slash-Free `meta.json`:** Removed `/` from Adrenotools `meta.json` `"name"` fields (`"Parsnip Universal v7.0 r9"` / `"Parsnip ARMSX2 v7.0 r9"`) to prevent Bannerlator/Winlator `"tmp"` driver extraction bugs.

---

## v8.0 (`r10`) Android 10–17 Universal Edition Additions

- **Zero Unknown-GPU Blackscreens (`pan_model.c`):** Added a safe generic architecture fallback in `pan_get_model()` so any unlisted Mali `gpu_id` (`v6–v14`) automatically falls back to a safe baseline model matching its `arch_major` instead of returning `NULL` and failing every shader. Explicit rows cover `G31`, `G51`, `G52`, `G71`, `G72`, `G76`, `G57`, `G68`, `G77`, `G78`, `G78AE` (`0x9202`), `G310`, `G510`, `G610`, `G710`, `G615`, `G715`, `G720`, `G725`, `G925-Immortalis`, and `G1-Ultra`.
- **CSF Multi-uAPI Probe (`kbase_kmod.c`):** Probes `CS_QUEUE_GROUP_CREATE` (48/56/64 bytes) and `CS_TILER_HEAP_INIT` (32/24/40 bytes) with automatic `ENOTTY` (`err=25`) fallback across `mali_kbase r32p1–r54p1` kernels (Dimensity 8000/8100/8200/9000/9200+).
- **Anti-Reboot & Anti-SIGBUS Fault Hardening (`kbase_kmod.c`):** Propagates kbase GPU fault events via `kdev->device_lost` while cleanly signaling waiting syncobjs without unmapping live BOs, preventing app `SIGBUS` crashes and deadlocks.
- **Adaptive RAM-Tier Heap Scaling (`panvk_physical_device.c`):** Auto-scales reported `DEVICE_LOCAL` Vulkan heap size from `sysinfo()` total RAM when `PARSNIP_HEAP_PERCENT` is unset: `<= 4.5 GiB -> 0.35`, `<= 6.5 GiB -> 0.50`, `> 6.5 GiB -> 0.75` (overrideable via `PARSNIP_HEAP_PERCENT` or `parsnip_env.txt`).
- **Android 10–17 (API 29+) Symbol Cleanliness (`kbase_standalone_shims.c`):** Implements all 13 C11 `<threads.h>` functions (`mtx_*`, `cnd_*`, `thrd_*`) over `pthread_*@LIBC` (API 21), eliminating every `@LIBC_R` (API 30) dependency so `vulkan.panvk_kbase.so` loads natively on Android 10 through Android 17.

---

## v9.0 (`r11`) All-Purpose Universal Mali Vulkan 1.4 Engine Additions

- **Dual-Mode Binary (`vulkan-android.sym` / `panvk_instance.c` / `panvk_bcn_builtin.c`):** Exports BOTH Android `HMI` (`hwvulkan_module_t`) AND standard Khronos Vulkan ICD entrypoints (`vk_icdNegotiateLoaderICDInterfaceVersion`, `vk_icdGetInstanceProcAddr`, `vk_icdGetPhysicalDeviceProcAddr`) from the exact same `vulkan.panvk_kbase.so`, routing both paths cleanly through `parsnip_env.txt`, built-in GPU `BC1–BC7`, and `PARSNIP_SPOOF` with zero recursion.
- **Live `/proc/meminfo` `VK_EXT_memory_budget` (`panvk_physical_device.c`):** Reads live `MemAvailable` and `MemTotal` from `/proc/meminfo` and reserves OS safety headroom (`1.0 GiB` on `<= 6 GB`, `1.5 GiB` on `8 GB`, `2.3 GiB` on `12+ GB`, scaling smoothly under pressure with a `128 MiB` floor) so `llama.cpp`, `Godot 4`, `Unity`, and `DXVK` adapt dynamically to real Android memory pressure.
- **Disk Shader Cache Android/Termux Fallback (`panvk_physical_device.c`):** Automatically falls back to `$TMPDIR` or `/data/local/tmp` when `MESA_SHADER_CACHE_DIR` / `XDG_CACHE_HOME` are unset, enabling persistent disk shader cache hits for Godot 4, `llama.cpp`, and Termux workloads.
- **Local AI Guard (`panvk_vX_physical_device.c`):** Keeps `VK_KHR_cooperative_matrix` intentionally OFF by default on Mali (avoiding the documented 2.4× prefill regression in `llama.cpp` #30006 due to 32 KB `maxComputeSharedMemorySize`; opt-in via `PARSNIP_COOP_MATRIX=1`), while exposing `VK_KHR_shader_integer_dot_product`, `8-bit`/`16-bit` storage, `FP16`/`INT8`, subgroup extended types, `subgroup_size_control`, `maintenance4`, and `4095 MiB` `maxStorageBufferRange`.
- **Timeline Syncobj `WAIT_ANY` & `QUERY`/`SIGNAL` (`kbase_kmod.c`):** Added `DRM_IOCTL_SYNCOBJ_QUERY` (`0xC9`), `DRM_IOCTL_SYNCOBJ_TIMELINE_WAIT` (`0xCA`), and `DRM_IOCTL_SYNCOBJ_TIMELINE_SIGNAL` (`0xCB`) backed by `pthread_cond_wait` / `pthread_cond_timedwait` (zero busy-spinning).

---

## v10.0 (`r12`) Complete Boss Edition Additions

- **D3D12 `robustBufferAccess2` & `robustImageAccess2` on Valhall `v9` (`panvk_vX_physical_device.c`):** Enabled `robustBufferAccess2 = PAN_ARCH >= 9` and `robustImageAccess2 = PAN_ARCH >= 9` and silicon-verified out-of-bounds buffer (`idx=999` on 64 B SSBO -> `0x0`) and image (`(999,999)` on 4×4 `R8G8B8A8` -> `(0.0,0.0,0.0,0.0)`) reads on Mali-G57 with zero kernel faults.
- **50% VRAM-Saving `PANVK_BC_MODE=lowmem` (`bcn_shaders/bc1_lowmem.comp` / `panvk_bcn_builtin.c`):** Maps `BC1_RGB_UNORM` / `BC1_RGBA_UNORM` to `VK_FORMAT_R5G6B5_UNORM_PACK16` (`16 bpp`, exact `50.0%` VRAM reduction vs `R8G8B8A8_UNORM`) using a single-pass `r16ui` compute decoder while keeping `vkCmdCopyImage` and `vkCmdBlitImage` 100% functional.
- **Driver-Side GPU Load & VRAM Telemetry (`kbase_kmod.c`):** Tracks live allocated `kbase` BO VRAM bytes (`g_kbase_vram_bytes`), submit rate, and active GPU busy time, writing MangoHud-compatible `gpu_load_pct`, `vram_used_mb`, `vram_budget_mb`, and `submits_per_sec` to `$TMPDIR/parsnip_stats.txt` (or `/data/local/tmp/parsnip_stats.txt`) when `PARSNIP_HUD_STATS=1` (`hud_stats=1` in `parsnip_env.txt`).
- **CSF Tiler OOM Incremental Rendering (`kbase_kmod.c`):** Sets `BASE_CSF_TILER_OOM_IR` on `CS_QUEUE_GROUP_CREATE` for `v11–v13` by default (overrideable via `PANVK_KBASE_TILER_IR=0`).
- **Standalone `parsnip-probe` CLI & Magisk Systemless Module:** Zero-Termux-dependency `arm64-v8a` diagnostic CLI (`libdl.so`, `libm.so`, `libc.so` only) + systemless Magisk/KernelSU/APatch module auto-detecting `/vendor/lib64/hw/vulkan.*.so` without touching `/vendor`.

---

## v11.0 (`r13`) 100-Issue Master Fix Edition Additions

- **Huawei Kirin 980/990 & `v14`/`v15` Safety (`kbase_kmod.c` / `panvk_image.c`):** Added `kirin56` (`56`-byte stride) to `kbase_atom_specs[4]`, `timestamp_frequency == 0 -> 1 GHz` fallback, automatic Kirin AFBC disable (`kirin`/`hi36`/`hi62` or `PARSNIP_FORCE_LINEAR=1`), `BASE_CSF_TILER_OOM_IR` auto-disabled on `v14` (`Mali-G1-Ultra`), and clear diagnostic logging on `arch_major >= 15`.
- **ARMSX2 `ROAA` + `ASTC` + `EDS3` (`panvk_vX_physical_device.c`):** Enabled `VK_EXT_rasterization_order_attachment_access` & `VK_ARM_rasterization_order_attachment_access` for `PAN_ARCH >= 9` (`143` extensions total) and gated `VK_KHR_internally_synchronized_queues` off for Vulkan 1.0 instances.
- **Depth-Only Transfer & Blit Fix (`panvk_image.c` / `bcn_depth_blit.comp` / `panvk_bcn_builtin.c`):** Disabled AFBC on transfer/blit depth-stencil images (fixing `v9` JM `D32_SFLOAT` returning `0.0000`) and added a compute depth-blit path (`D32_SFLOAT` & `D16_UNORM`, sub-`1×` Eden `BlitScaleHelper` verified at exact `0.3750`).
- **Emulator Hardening (`panvk_device_memory.c` / `bc6h_decode.comp` / `panvk_bcn_builtin.c`):** Added `panvk_GetMemoryFdPropertiesKHR` non-zero `memoryTypeBits` fallback, `PARSNIP_FP16_CLAMP=1` (`[-65504.0, +65504.0]` finite clamp for Switch HDR bloom), and `PARSNIP_MSAA2X_FALLBACK=4x|1x|off` safe remap for `VK_SAMPLE_COUNT_2_BIT`.
- **100-Issue Ecosystem Audit:** Documented in [docs/AUDIT_100_ISSUES.md](AUDIT_100_ISSUES.md).

---

## v12.0 (`r14`) 16 KiB Page-Size & Block-4×4 Turbo Additions

- **16 KiB ELF Alignment & Dynamic Runtime Page Size (`kbase_kmod.c` / build scripts):** Linked `vulkan.panvk_kbase.so`, `libVkLayer_mali_compat.so`, and `parsnip-probe` with `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384` (verified `Align 0x4000` on every `PT_LOAD` segment) and replaced hardcoded 4 KiB host `mmap`/alignment assumptions in `kbase_kmod.c` with cached `sysconf(_SC_PAGESIZE)` while preserving kbase's 4 KiB GPU MMU page units.
- **Block-4×4 Turbo BC1 & `lowmem` Decoders (`bc1_decode.comp` / `bc1_lowmem.comp` / `panvk_bcn_builtin.c`):** Upgraded `BC1` and `BC1_lowmem` to decode an entire 4×4 block (16 pixels) per compute invocation with a precomputed 4-color palette (`1.40 ms` for `1024×1024` on Mali-G57 MC2), added `VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT` for 3D BCn images, and verified 4-layer 2D Array BC1 decoding.
- **Mesa 26.2/27.0 Extension Audit:** Verified `VK_EXT_image_2d_view_of_3d`, `VK_EXT_scalar_block_layout`, `VK_EXT_depth_clip_control`, and `VK_EXT_border_color_swizzle` active on `v9` JM (`VK_EXT_conservative_rasterization` honestly gated to `v11+`).
- **Legal & Copyright Overhaul:** Standardized `Copyright © 2026-2027 Ammar Ashraf` (`MIT License`) across all authored files and added [NOTICE.md](../NOTICE.md).

---

## v13.0 (`r15`) 200-Issue Master Edition Additions

- **Immutable `.note.parsnip` ELF Provenance (`kbase_standalone_shims.c` / `mali_compat_layer.c` / `parsnip_probe.c`):** Embedded a spec-compliant `Elf64_Nhdr` (`n_type = 0x50415253`, `"PARSNIP"`) section preserved across `llvm-strip --strip-unneeded`, safely traversed by Mesa's `build_id_find_nhdr_for_addr()`, and verified via `parsnip-probe --verify` and `parsnip-probe --json`.
- **Block-4×4 Turbo `BC1–BC5` & Expanded `lowmem` (`layer/bcn_shaders/` / `panvk_bcn_builtin.c`):** Upgraded `BC2`, `BC3`, `BC4`, and `BC5` to Block-4×4 per invocation alongside `BC1`, and added `bc3_lowmem.comp` (`R4G4B4A4_UNORM_PACK16`, exact 50.0% VRAM reduction).
- **Per-App `[package.name]` Profiles, Scoped-Storage Lookup & 4 MiB Log Cap (`panvk_bcn_builtin.c`):** Matches INI `[section]` headers against `/proc/self/cmdline`, searches 5 config paths, and auto-rotates `parsnip_log.txt` at 4 MiB.
- **GPU Hang Watchdog (`kbase_kmod.c`):** Added configurable `PARSNIP_WATCHDOG_MS` (default `8000 ms`, `0`=infinite) in `kbase_sync_wait` with per-device `device_lost` isolation.
- **200-Issue Audit & Sponsorship:** Added [docs/AUDIT_200_ISSUES.md](AUDIT_200_ISSUES.md) and `.github/FUNDING.yml`.
