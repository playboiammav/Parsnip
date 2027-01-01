# Parsnip DirectX Readiness Matrix (`DXVK` & `vkd3d-proton`)

> [!IMPORTANT]
> **Zero Faked Features Policy:** Parsnip never spoofs unsupported Vulkan hardware features. Run `parsnip-probe --dx-report` on your device at any time to generate a live, hardware-accurate DirectX matrix directly from your Mali silicon.

---

## Architecture-by-Architecture DirectX Matrix (`v14.0 / r16`)

| DirectX API | Bifrost JM (`v6/v7` — G52/G72/G76) | Valhall JM (`v9` — G57/G68/G77/G78) | Valhall / 5th-Gen CSF (`v10–v14` — G610/G710/G715/G720/G925) |
| :--- | :--- | :--- | :--- |
| **Vulkan Core API** | `1.3.370` | `1.4.370` | `1.4.370` (CSF Beta) |
| **Direct3D 8 / 9** (`DXVK`) | **READY** (`BC1–BC7`, `GPL`, `customBorder`, `depthClip`, `vtxDiv`) | **READY** (`BC1–BC7`, `GPL`, `customBorder`, `depthClip`, `vtxDiv`, hardware Z/Reverse-Z) | **READY** (`BC1–BC7`, `GPL`, full `v10+` feature set) |
| **Direct3D 10** (`DXVK`) | **PARTIAL** (`BC1–BC7`, `GPL`, `demote`; no `shaderClipDistance` / `GS`) | **PARTIAL** (`BC1–BC7`, `GPL`, `demote`, Reverse-Z; no `shaderClipDistance` / `GS` by default) | **PARTIAL** (`BC1–BC7`, `GPL`, `demote`, `GS` via CSF; no `shaderClipDistance`) |
| **Direct3D 11 FL 11_0** (`DXVK`) | **PARTIAL** (`BC1–BC7`, `GPL`, `fsStores`, `demote`; no `tessellation` / `clip`) | **PARTIAL** (`BC1–BC7`, `GPL`, `fsStores`, `demote`, Neg-VP, Reverse-Z, `*2` copy/blit; no `tessellation` / `clip`) | **PARTIAL** (`BC1–BC7`, `GPL`, `fsStores`, `demote`, `drawIndirectCount`; no `tessellation` / `clip`) |
| **Direct3D 11 FL 11_1** (`DXVK`) | **LIMITED** (`logicOp`, `dualSrc`; no `vpStores`, `tessellation`, `clip`) | **LIMITED** (`logicOp`, `dualSrc`, `maint5/6` core; no `vpStores`, `tessellation`, `clip`) | **PARTIAL** (`logicOp`, `dualSrc`, `maint5/6`, `drawIndirectCount`; no `tessellation` / `clip`) |
| **Direct3D 12 FL 12_0** (`vkd3d-proton`) | **LIMITED** (no `robustness2` / `mutableDesc` / `drawIndirectCount`) | **PARTIAL** (`robustness2` (`nullDesc`+`robBuf2`+`robImg2`), `mutableDesc`, `timeline`, `BC1–BC7`, `maint5`; `drawIndirectCount` CSF-only) | **READY** (`robustness2`, `mutableDesc`, `drawIndirectCount`, `timeline`, `BC1–BC7`, `maint5`) |
| **Direct3D 12 FL 12_1** (`vkd3d-proton`) | **LIMITED** | **PARTIAL** (missing `VK_EXT_fragment_shader_interlock` ROV & `drawIndirectCount`) | **PARTIAL** (missing `VK_EXT_fragment_shader_interlock` ROV) |

---

## Verified Silicon Feature Checklist on Mali-G57 MC2 (`v9` JM)

### Real `vkd3d-proton` (`device.c`) & `DXVK` (`dxvk_adapter`) Gate Table (`v14.3 / r19`)

| Gate Checked by Upstream DXVK / vkd3d-proton | Bifrost (`v6/v7`) | Valhall JM (`v9`) | CSF (`v10–v14`) | Notes |
| :--- | :--- | :--- | :--- | :--- |
| `samplerMirrorClampToEdge` (`vkd3d` hard gate) | **YES** | **YES** | **YES** | Core Vulkan 1.2 |
| `robustBufferAccess2` + `robustImageAccess2` (`vkd3d` hard gate) | NO | **YES** | **YES** | Silicon-verified OOB reads |
| `nullDescriptor` (`vkd3d` hard gate) | NO | **YES** | **YES** | `VK_EXT_robustness2` |
| `shaderDrawParameters` (`vkd3d` hard gate) | **YES** | **YES** | **YES** | Core Vulkan 1.1 |
| `VK_KHR_push_descriptor` (`vkd3d` hard gate) | **YES** | **YES** | **YES** | Core Vulkan 1.4 (`f14.pushDescriptor`) |
| `maintenance5` + `maintenance6` (`vkd3d` hard gate) | **YES** | **YES** | **YES** | Core Vulkan 1.4 (`f14.maintenance5/6`) |
| `VK_EXT_mutable_descriptor_type` (`vkd3d` heap) | NO | **YES** | **YES** | `PAN_ARCH >= 9` |
| `VK_EXT_graphics_pipeline_library` (`DXVK` GPL) | **YES** | **YES** | **YES** | Reduces shader stutter |
| `VK_EXT_memory_budget` (`DXVK` adapter memory) | **YES** | **YES** | **YES** | 250 ms cached `/proc/meminfo` |
| `textureCompressionBC` (`BC1–BC7`, `*2` copy/blit) | **YES** | **YES** | **YES** | Built-in Block-4x4 GPU decoder |
| `VK_KHR_draw_indirect_count` (`vkd3d` `ExecuteIndirect`) | NO | NO | **YES** | CSF-only (`PAN_ARCH >= 10`) |
| `VK_EXT_fragment_shader_interlock` (`D3D12` ROV) | NO | NO | NO | Upstream PanVK not implemented |
| `shaderClipDistance` / `shaderCullDistance` | NO | NO | NO | Upstream PanVK not lowered |
| `tessellationShader` | NO | NO | NO | Hardware/upstream gated |

- **Enabled & Silicon-Verified on Mali-G57 MC2 (`v9` JM):** All 6 `vkd3d-proton device.c` hard gates (`samplerMirrorClampToEdge`, `robustBufferAccess2/ImageAccess2`, `nullDescriptor`, `shaderDrawParameters`, `pushDescriptor`, `maintenance5/6`), `VK_EXT_graphics_pipeline_library`, `VK_EXT_mutable_descriptor_type`, `VK_EXT_shader_demote_to_helper_invocation`, `VK_EXT_custom_border_color`, `VK_EXT_depth_clip_enable`, `VK_EXT_vertex_attribute_divisor`, `VK_KHR_workgroup_memory_explicit_layout`, `VK_KHR_shader_subgroup_uniform_control_flow`, `VK_EXT_rasterization_order_attachment_access`, `VK_EXT_extended_dynamic_state3`, `VK_EXT_memory_budget`, `textureCompressionBC` (built-in Block-4x4 BC1–BC7 with Vulkan 1.3 `*2` copy/blit + `bufferRowLength` + tail mips), Negative-Height Viewport Y-flip, Reverse-Z (`D32_SFLOAT` `GREATER_OR_EQUAL`), and `subgroupAdd` (`subgroupSize=16`).
- **Honestly Hardware-Gated / Unimplemented (Not Faked):** `VK_KHR_draw_indirect_count` (CSF `v10+` only), `VK_EXT_fragment_shader_interlock` (ROV), `shaderClipDistance` / `shaderCullDistance` (not yet lowered in upstream Mesa 27 PanVK), `tessellationShader`.

---

## Golden Configs for Winlator / Mobox / Box64

### `parsnip_env.txt` (Recommended DXVK / vkd3d-proton Preset)

```ini
# Global balanced/compat preset
profile=compat

# 4 GB RAM phones: switch to lowmem (50% BC1/BC3 VRAM saved, sRGB gamma preserved)
# profile=lowmem

[com.winlator]
profile=compat
spoof=amd
hud_stats=1
```

### `dxvk.conf` (Recommended Companion Settings)

```ini
dxvk.enableGraphicsPipelineLibrary = True
dxvk.numCompilerThreads = 4
d3d9.maxFrameLatency = 1
d3d11.maxFrameLatency = 1
```

---

**Copyright © 2027 Ammar Ashraf**
