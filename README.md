<p align="center">
  <img src="assets/banner.svg" alt="PanVK-Mali-Kbase Banner" width="100%"/>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Vulkan-1.3.370-E11D48?style=flat-square&logo=vulkan&logoColor=white" alt="Vulkan 1.3.370"/>
  <img src="https://img.shields.io/badge/Mesa-27.0.0--devel-0284C7?style=flat-square" alt="Mesa 27.0.0-devel"/>
  <img src="https://img.shields.io/badge/Android-arm64--v8a%20(API%2029+)-10B981?style=flat-square&logo=android&logoColor=white" alt="Android arm64-v8a"/>
  <img src="https://img.shields.io/badge/Architectures-Bifrost%20v6%2Fv7%20%2B%20Valhall%20v9-6366F1?style=flat-square" alt="v6/v7/v9"/>
  <img src="https://img.shields.io/badge/Root-Not%20Required-059669?style=flat-square" alt="Zero Root"/>
  <img src="https://img.shields.io/badge/License-MIT-475569?style=flat-square" alt="MIT License"/>
</p>

---

## Why This Exists

Qualcomm Adreno devices on Android have long benefited from **Mesa Turnip over KGSL**, giving emulators and translation layers a modern, open-source Vulkan driver without touching the stock kernel. **ARM Mali devices had no equivalent** — upstream Mesa PanVK only targets the mainline Linux DRM `panfrost`/`panthor` kernel drivers, leaving millions of stock Android Mali phones locked to Arm's closed-source `libGLES_mali.so` (which lacks `textureCompressionBC`, `VK_EXT_multi_draw`, and open compiler control). **PanVK-Mali-Kbase bridges that gap**: it runs Mesa 27 PanVK directly on stock Android `/dev/mali0` (`mali_kbase 11.0`) as a zero-root, zero-dependency Adrenotools driver with built-in GPU BC1–BC7 decompression.

---

## Driver Comparison Matrix

| Capability | Arm Proprietary Blob (`libGLES_mali.so`) | Upstream Mesa PanVK (Linux DRM) | **PanVK-Mali-Kbase Universal (`r3`)** |
|---|---|---|---|
| **Kernel Requirement** | Stock Android `/dev/mali0` (`kbase`) | Mainline Linux `panfrost`/`panthor` DRM | **Stock Android `/dev/mali0` (`kbase 11.0`)** |
| **Root / `/vendor` Modification** | Pre-installed | Custom kernel required | **None (unprivileged `0666` `/dev/mali0`)** |
| **Android HAL (`HMI`) & `AHardwareBuffer`** | Native | Partial / DRM-dependent | **Full `HMI` HAL + MediaTek Gralloc Fix** |
| **Valhall `v9` JM Support (`G57`/`G68`/`G77`/`G78`)** | Yes | Not wired in `jm/` | **Full (`v6 + v7 + v9` in one binary)** |
| **BC1–BC7 Texture Compression** | **No** (`textureCompressionBC = FALSE`) | Hardware-dependent | **Built-in GPU BC1–BC7 + SRGB + Mips** |
| **`VK_EXT_multi_draw`** | **No** | No | **Built-in (`PANVK_BCN=1`)** |
| **GPU-Driven `DrawIndirect` / `DrawIndexedIndirect`** | Yes | `v6/v7` and `v10+` only | **Yes (`panlib_v9_draw_indirect` precomp)** |
| **Disk Shader Cache** | Proprietary | `zlib`/`zstd` | **Enabled (stock `/system/lib64/libz.so`)** |
| **Runtime Dependencies** | Vendor blobs | `libdrm`, `libc++_shared`, `libzstd` | **Stock Android `/system/lib64/` ONLY** |

---

## Architecture

<p align="center">
  <img src="assets/architecture.svg" alt="PanVK-Mali-Kbase Architecture" width="100%"/>
</p>

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the complete `mali_kbase` v11.0 ioctl specification, descriptor layouts, and Android WSI `sync_fd` audit.

---

## Supported Mali JM GPUs (`mali_kbase` v11.x)

| Architecture | PanVK Backend | Target Mali GPUs | Status |
|---|---|---|---|
| **Bifrost `v6`** | `libpanvk_v6.a` (JM) | Mali-G72, Mali-G51, Mali-G31 | Compiled in Universal `r3` |
| **Bifrost `v7`** | `libpanvk_v7.a` (JM) | Mali-G52, Mali-G76 | Compiled in Universal `r3` |
| **Valhall `v9`** | `libpanvk_v9.a` (JM) | **Mali-G57 (MC2 `0x9093`)**, Mali-G68, Mali-G77, Mali-G78 | **Hardware-verified on MT6789** |

---

## Key Engineering Breakthroughs

1. **Reverse-Engineering the `mali_kbase` v11.0 Userspace ABI**
   Captured live `/dev/mali0` ioctl traffic via `LD_PRELOAD` and validated a standalone bare-metal client (`baremetal/`): 72-byte `base_jd_atom` job submission (`KBASE_IOCTL_JOB_SUBMIT` `0x40108002`, `core_req = 0x4e` for compute/tiler, `0x41` for fragment), `SAME_VA` + `BASE_MEM_COHERENT_LOCAL` (`0x280f`) + executable `0x17` allocations with `MEM_EXEC_INIT`, and the exact 24-byte `KBASE_IOCTL_MEM_IMPORT` (`0xc0188016`, `BASE_MEM_IMPORT_TYPE_UMM = 2`) layout for zero-copy `dma-buf` imports.

2. **Enabling Valhall `v9` JM in Mesa 27 PanVK**
   Wired `PAN_ARCH == 9` across `jm/panvk_vX_cmd_draw.c` (`MALLOC_VERTEX_JOB` direct and indexed paths), diagnosed and fixed the `TEX_FETCH` zero-read bug by populating the dummy sampler in `driver_set[0]`, and authored GPU-driven OpenCL precomp kernels (`panlib_v9_draw_indirect` and `panlib_v9_draw_indexed_indirect` in `src/panfrost/libpan/draw_helper.cl`) using `PANLIB_BARRIER_JM_SUPPRESS_PREFETCH`.

3. **Cracking MediaTek Gralloc `native_handle_t` for Zero-Copy `AHardwareBuffer`**
   MediaTek's Gralloc populates `native_handle_t` with `fd[0] = anon_inode:gralloc_extra`, `fd[1] = /dmabuf`, and `fd[2] = /memfd:gralloc_shared_memory`. Patched `vk_android.c`, `panvk_android.c`, and `u_gralloc_fallback.c` to inspect `readlink("/proc/self/fd/<fd>")` and select the actual `/dmabuf` fd with a `DRM_FORMAT_MOD_LINEAR` fallback.

4. **Zero-Layer Built-in GPU BC1–BC7 Decompression**
   Compiled 7 `spirv-opt -Os` GLSL 450 compute shaders covering **all 16 BCn `VkFormat` values (`131..146`)** — including full 14-mode BC6H HDR (`rgba16f`), full 8-mode BC7 (2-subset/3-subset partitions, p-bits, rotation, dual indices), SRGB mutable views (`MUTABLE_FORMAT_BIT | EXTENDED_USAGE_BIT`), and mipmaps — hooked directly into `vk_android_hal_open()` via `panvk_bcn_builtin.c` (`PANVK_BCN=1|0`).

5. **Zero-Dependency Standalone Android HAL Linking**
   Replaced `libdrm.so` and debug-only `SPIRV-Tools` / `libc++_shared.so` dependencies via `kbase_standalone_shims.c` (forwarding `drmSyncobj*` to a process-global `_IOC_NR`-dispatched syncobj table in `kbase_kmod.c`), linked directly with `ld.lld` stripping all Termux `RUNPATH`/`RPATH` entries, and linked Disk Shader Cache against stock Android `/system/lib64/libz.so`.

---

## Verified Hardware Benchmarks & Test Matrix

All tests were executed on **Mali-G57 MC2 (`0x90930010` / MediaTek Helio G99 MT6789)** as an **unprivileged Android app (`uid=10358`, `u:r:untrusted_app_27:s0`)** inside a clean environment (`env -i PATH=/system/bin:/vendor/bin`, **no `su`**, **no `LD_LIBRARY_PATH`**, **zero Mali faults in `dmesg`**):

| Verification Suite | Test Case | Result | Measured Output |
|---|---|---|---|
| **All-In-One `r3` HAL** (`test_panvk_r3_allinone.c`) | Default `PANVK_BCN=1` / `PANVK_BCN=0` | **PASS** | `textureCompressionBC = TRUE` / `FALSE` |
| **Built-in BCn on PanVK** | BC1, BC3, BC5, BC6H (HDR), BC7 (M6 & M7) | **ALL PASS** | `failures=0`, bit-exact vs CPU reference |
| **Standalone BCn Layer** (`vk_bcn_e2e_test.c`) | All 7 families (BC1–BC7) + `BC7_SRGB` + Mip 1 | **ALL PASS** | `16/16` formats advertised, `failures=0` |
| **Indirect Draw & Dispatch** (`test_panvk_r2_stress.c`) | `DrawIndirect`, `DrawIndexedIndirect`, `DispatchIndirect` | **ALL PASS** | `512/3584` tri, `4096/4096` AFBC quad, `1.002563` FMA |
| **100-Frame Pipelined AHB Stress** | 3 rotating AHBs, `VkFence` + `VkSemaphore` | **PASS** | **`30.24 ms` total (`0.302 ms/frame`, `3,306.7 FPS`)**, **`VmRSS: 279436 -> 279436 KiB` (`+0 KiB`)** |

### Clean ELF Verification (`readelf -d vulkan.panvk_kbase.so`, `7.8 MiB` stripped)

```text
0x0000000000000001 (NEEDED)          Shared library: [libhardware.so]
0x0000000000000001 (NEEDED)          Shared library: [liblog.so]
0x0000000000000001 (NEEDED)          Shared library: [libnativewindow.so]
0x0000000000000001 (NEEDED)          Shared library: [libsync.so]
0x0000000000000001 (NEEDED)          Shared library: [libm.so]
0x0000000000000001 (NEEDED)          Shared library: [libz.so]
0x0000000000000001 (NEEDED)          Shared library: [libdl.so]
0x0000000000000001 (NEEDED)          Shared library: [libc.so]
0x000000000000000e (SONAME)          Library soname: [vulkan.panvk_kbase.so]
```
*(Empty `RUNPATH`/`RPATH`, zero `libdrm.so`, zero `libc++_shared.so`, zero `libzstd.so`.)*

---

## Installation & Runtime Tuning

### 1. Adrenotools Custom Driver (Recommended — All-In-One)
Import `release/PanVK_Mali_Kbase_Universal_r3.zip` directly in any Adrenotools-compatible Android emulator/frontend (Winlator, Eden, Sudachi, Citron, Vita3K, RPCSX). No external layer or root access is needed.

### 2. Standalone BC1–BC7 Layer (For Stock Arm `libGLES_mali.so`)
Copy `release/libVkLayer_mali_compat.so` (`123 KiB`, `NEEDED`: `liblog.so`, `libdl.so`, `libc.so`) and `release/VkLayer_mali_compat.json` into your Vulkan layer path and enable `VK_LAYER_MALI_compat`.

### 3. Stock Driver DFC Profile
```bash
export MALI_DEBUG_CONFIG=/path/to/release/mali_dfc_best.config
```

### Runtime Environment Variables

| Variable | Values | Default | Effect |
|---|---|---|---|
| `PANVK_BCN` | `0` / `1` | `1` | Enable or bypass built-in GPU BC1–BC7 + `VK_EXT_multi_draw` wrapper |
| `PANVK_NOAFBC` | `0` / `1` | `0` | Force linear / disable AFBC compression for debugging game rendering |
| `PANVK_USE_KBASE` | `0` / `1` | auto | Force `/dev/mali0` kbase backend discovery |
| `PANVK_DEBUG` | `trace`, `sync`, `noafbc` | unset | Mesa PanVK debug flags (`pandecode` tracing, sync waits, etc.) |

---

## Reproducible Build

```bash
# 1. Build standalone Universal r3 Android HAL (v6/v7/v9 + Disk Shader Cache + built-in BC1-BC7)
./patches/build_panvk_android.sh /path/to/mesa ./build_panvk_android /path/to/android_headers

# 2. Build standalone BC1-BC7 Vulkan compatibility layer
./layer/build_layer.sh
```

---

## Repository Layout

```text
PanVK-Mali-Kbase/
├── assets/                   # Custom SVG hero banner & architecture diagram
├── baremetal/                # Standalone /dev/mali0 kbase v11.0 C11 clients
├── docs/                     # Deep-dive technical architecture & ioctl docs
├── layer/                    # Standalone pure-C11 BC1-BC7 + multi_draw layer & GLSL shaders
├── patches/                  # Clean Mesa 27 unified diff, kbase shims, built-in BCn hook, build script
├── release/                  # Universal r3 Adrenotools zip, standalone layer, DFC config, SHA256SUMS
└── tests/                    # Unprivileged AHB stress, BC1-BC7 E2E, and full-stack verification tests
```
