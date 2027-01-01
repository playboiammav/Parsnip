# Mali `mali_kbase` Clean-Room Kernel ABI Audit (`v14.2 / r18`)

This document summarizes the clean-room byte-level ABI audit performed across **24 open-source Linux kernel `mali_kbase` vendor/DDK trees** covering MediaTek, Google Tensor (G1–G4), Samsung Exynos, Huawei Kirin, Unisoc, Amlogic, ChromeOS Bifrost, and ARM Official DDK (`r10p0` through `r52p0`).

---

## 1. Audited Vendor & DDK Inventory (24 Trees)

| Vendor Family | Audited Trees | DDK Range | Architecture Mode |
| :--- | :--- | :--- | :--- |
| **MediaTek** | `mediatek_mt6761_helio`, `mediatek_mt6877_infinix`, `mediatek_mt6895_oneplus`, `mediatek_dimensity_duchamp_modules` | `r13p0` – `r44p0` | JM (`v6/v7/v9`) + CSF (`v10–v14`) |
| **Google Tensor** | `tensor_raviole_g1`, `tensor_pantah_g2`, `tensor_shusky` (G3), `tensor_caimito_g4` | `r32p1` – `r52p0` | JM (`v9` G1) + CSF (`v10–v11` G2–G4) |
| **Samsung Exynos** | `exynos_9820`, `exynos_990`, `exynos_1280_a53`, `exynos_1380_a54`, `exynos_2100_s21` | `r32p1` – `r44p0` | JM (`v7/v9`) + CSF headers |
| **Huawei Kirin** | `kirin_710`, `kirin_970`, `kirin_980`, `kirin_990`, `kirin_9000` | `r10p0` – `r14p0`+ | JM (`v6/v7/v9`) + CSF headers |
| **Unisoc** | `unisoc_ums9230_t606`, `unisoc_ums9620_mu300` | `r28p0` – `r40p0` | JM (`v9`) + CSF headers |
| **Amlogic & ChromeOS** | `amlogic_mali_driver`, `chromeos_bifrost` | `r10p0` – `r32p1` | JM (`v6/v7`) + CSF (`_1_6`) |
| **ARM Reference DDK** | `arm_bifrost_github`, `arm_ddk_reference_nest` | `r10p0` – `r25p0`+ | JM + CSF reference |

---

## 2. ABI Mismatches Found & Clean-Room Fixes Applied (`r18`)

| Area | Pre-`r18` Parsnip Behavior | Verified 24-Tree Kernel ABI | Clean-Room Fix Implemented |
| :--- | :--- | :--- | :--- |
| **`CS_QUEUE_GROUP_CREATE`** | Used `nr=0x40` (64), sizes `48/56/64B`, zero masks | `nr=58` (`0x3a`): **`112B`** (`r44p0–r52p0`: Tensor G3/G4, Exynos 1380, MediaTek Duchamp) or **`40B`** (`r34–r40`); `nr=42` (`0x2a`, `_1_6`): **`32B`** (`r25–r32`). Non-zero `tiler/fragment/compute` masks & `cs_min`/`*_max` required at bytes `0..28`. | Exact probe order `nr=58(112B) -> nr=58(40B) -> nr=42(32B)` with valid core masks & limits populated at offsets `0..28`, `csi_handlers` at `+29`, `group_handle` read from `+0`. |
| **`CS_TILER_HEAP_INIT`** | Used `nr=0x43` (67), sizes `32/24/40B`, `u32 target_in_flight` | `nr=48` (`0x30`): **`24B`** (`r38p1–r52p0` with `buf_desc_va` at `+16`) or **`16B`** (`_1_13` / `r25–r34`). `target_in_flight` is `u16` at `+12`, `group_id` is `u8` at `+14`. | Exact probe `nr=48(24B) -> nr=48(16B)` with `u16 target_in_flight` at `+12` and `u8 group_id` at `+14`. |
| **`MEM_ALLOC_EX`** | Used `nr=0x37` (55), sizes `56/72B` | `nr=59` (`0x3b`), **`64B`** across all 13 trees (8× `u64` input, `flags`/`gpu_va` output at `+0`/`+8`). | Fixed to `nr=59(64B)` with `72B` fallback for vendor extensions. |
| **`CS_QUEUE_*` & `MEM_SYNC`** | Hex/decimal mismatch (`0x3c`/`0x3a`/`0x39`, `0x14`) | `CS_QUEUE_REGISTER=36(16B)`, `KICK=37(8B)`, `BIND=39(16B)`, `REGISTER_EX=40(40B)`, `MEM_SYNC=15(32B)`. | Corrected all ioctl numbers and struct sizes in `kbase_kmod.c`. |
| **`CS_GET_GLB_IFACE`** | `parsnip-probe --dump-kbase` passed `40B` | `nr=51` (`0x33`), **`24B`** across all 18 CSF trees. | Fixed `--dump-kbase` to `_IOWR(0x80, 51, uint8_t[24])`. |
| **`GPUPROPS` IDs** | `RAW_GPU_FEATURES` (`85`) unparsed; `--dump-kbase` read `COH` from `62` | `RAW_GPU_FEATURES=85` (18 trees), `RAW_COHERENCY_MODE=60` (24 trees), `RAW_GPU_ID=55` (24 trees). | Parsed prop `85` into `props->gpu_features` in `kbase_kmod.c` and fixed prop `60` + `85` in `--dump-kbase`. |
| **`BASE_MEM_*` Bitmasks** | `CPU_RD=0..GPU_EX=4`, `COH_SYS=10`, `COH_LOC=11`, `CACHED=12`, `SAME_VA=13`, `UNCACHED_GPU=21` | **100% consistent** across all 23–24 trees (0 shifted bits). | Verified unchanged; strictly enforced in `libmock_mali0.so`. |
| **JM `base_jd_atom` Layouts** | Probed `mtk72`, `arm72`, `arm64`, `kirin56` | Confirmed `72B` (`seq_nr+jc@+8`: MediaTek `frame_nr`, Kirin `thro`), `64B` (`jc@+0`: Exynos 9820/990), and `56B` (`jc@+0`: Kirin 990 `kirin56`, standard ARM/Unisoc/Amlogic/ChromeOS). | All layouts covered by runtime auto-probe and strictly enforced in `libmock_mali0.so`. |

---

## 3. `MT6989 rothko` / `MT6985`, `r52p0` DDK, & Android 14–17 Gralloc4/5 AFBC Audit (`v14.3 / r19`)

| Area | Audited Reference Trees | Findings & Clean-Room Fixes (`r19`) |
| :--- | :--- | :--- |
| **MediaTek `MT6989 rothko` / `MT6985`** | `rothko_modules` (`mali_avalon r44p0/r44p1/r44p1_dev2`, `mali_valhall r38p1/r43p0`) | Confirmed **100% byte-level match** with `r18` ioctls (`MEM_ALLOC_EX nr=59 64B`, `CS_QUEUE_GROUP_CREATE nr=58 112B` on `r44p0/r44p1` and `40B` on `r38p1/r43p0`, `CS_TILER_HEAP_INIT nr=48 24B`, `CS_GET_GLB_IFACE nr=51 24B`, `MEM_SYNC nr=15 32B`). Added strict **`mtk_mt6989_g720`** (`rothko` Dimensity 9300+ `v12` CSF) mock profile. |
| **ARM Official DDK `r51p0` / `r52p0`** | `tensor_caimito_android16` (`r51p0-00eac0`, `r52p0-00eac0`) | Confirmed `CS_QUEUE_GROUP_CREATE` remains `nr=58` `112B` (adds optional `u8 neural_max` at `+30` and `u8 cs_fault_report_enable` at `+31`, zero-safe) and `CS_TILER_HEAP_INIT` remains `nr=48` `24B`. |
| **AOSP Gralloc4/5 (Android 14–17) & ARM Mali AFBC** | `aosp_frameworks_native`, `aosp_hardware_interfaces` (`StandardMetadataType`, `IMapper 4/5`), `arm_mali_gralloc_amlogic_khadas` | Caught edge cases where OEM Gralloc4/5 returns `DRM_FORMAT_MOD_INVALID`, `num_planes=0`, or newer ARM AFBC extension bits (`USM`/`BCH`) unrecognized by Mesa, which would trigger `assert(panvk_image_can_use_mod(...))`. Fixed in `vk_android.c` (sanitize `DRM_FORMAT_MOD_INVALID -> DRM_FORMAT_MOD_LINEAR` & `num_planes >= 1`) and `panvk_image.c` (graceful fallback to `DRM_FORMAT_MOD_LINEAR` in `panvk_image_get_explicit_mod()`). |

---

**Copyright © 2027 Ammar Ashraf**
