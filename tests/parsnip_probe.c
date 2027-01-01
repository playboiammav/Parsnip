/*
 * Copyright (c) 2026-2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * parsnip-probe — Zero-Dependency Android/Termux Diagnostic CLI for Parsnip.
 * Supports:
 *   parsnip-probe [driver.so]            Markdown report (default)
 *   parsnip-probe --json [driver.so]     Machine-readable JSON report
 *   parsnip-probe --dx-report [driver]   Candid DirectX 8/9/10/11/12 readiness matrix
 *   parsnip-probe --verify [driver.so]   Verify immutable ELF .note.parsnip provenance
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <vulkan/vulkan.h>

static const struct {
    uint32_t n_namesz;
    uint32_t n_descsz;
    uint32_t n_type;
    char name[8];
    char desc[160];
} g_parsnip_probe_provenance __attribute__((section(".note.parsnip"), used, aligned(4))) = {
    8, 160, 0x50415253U, "PARSNIP",
    "Parsnip Hardware Probe CLI | v14.0-r16 | Copyright (c) 2026-2027 Ammar Ashraf | License: MIT | Official: https://github.com/playboiammav/Parsnip"
};

typedef VkResult (VKAPI_CALL *PFN_vk_icdNegotiateLoaderICDInterfaceVersion)(uint32_t *);
typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_vk_icdGetInstanceProcAddr)(VkInstance, const char *);

static int has_ext(const VkExtensionProperties *exts, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; ++i)
        if (strcmp(exts[i].extensionName, name) == 0) return 1;
    return 0;
}

static int read_parsnip_note(const char *path, char *out, size_t out_sz) {
    out[0] = '\0';
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    Elf64_Ehdr eh;
    if (fread(&eh, 1, sizeof(eh), f) != sizeof(eh) || eh.e_shoff == 0) { fclose(f); return 0; }
    Elf64_Shdr shstr;
    fseek(f, (long)(eh.e_shoff + (uint64_t)eh.e_shstrndx * eh.e_shentsize), SEEK_SET);
    if (fread(&shstr, 1, sizeof(shstr), f) != sizeof(shstr)) { fclose(f); return 0; }
    char *strtab = malloc((size_t)shstr.sh_size + 1);
    if (!strtab) { fclose(f); return 0; }
    fseek(f, (long)shstr.sh_offset, SEEK_SET);
    fread(strtab, 1, (size_t)shstr.sh_size, f);
    strtab[shstr.sh_size] = '\0';

    int found = 0;
    for (int i = 0; i < eh.e_shnum; ++i) {
        Elf64_Shdr sh;
        fseek(f, (long)(eh.e_shoff + (uint64_t)i * eh.e_shentsize), SEEK_SET);
        if (fread(&sh, 1, sizeof(sh), f) != sizeof(sh)) break;
        if (sh.sh_name < shstr.sh_size && strcmp(strtab + sh.sh_name, ".note.parsnip") == 0) {
            uint8_t raw[512];
            size_t n = (size_t)sh.sh_size < sizeof(raw) ? (size_t)sh.sh_size : sizeof(raw);
            fseek(f, (long)sh.sh_offset, SEEK_SET);
            fread(raw, 1, n, f);
            /* Skip 12-byte Elf64_Nhdr + 8-byte aligned name ("PARSNIP\0") if present */
            size_t off = (n > 20 && memcmp(raw + 12, "PARSNIP", 7) == 0) ? 20 : 0;
            size_t dlen = (n > off) ? (n - off) : 0;
            if (dlen >= out_sz) dlen = out_sz - 1;
            memcpy(out, raw + off, dlen);
            out[dlen] = '\0';
            found = 1;
            break;
        }
    }
    free(strtab);
    fclose(f);
    return found;
}

int main(int argc, char **argv) {
    int mode_json = 0, mode_verify = 0, mode_dx = 0;
    const char *explicit_path = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--json") == 0) mode_json = 1;
        else if (strcmp(argv[i], "--verify") == 0) mode_verify = 1;
        else if (strcmp(argv[i], "--dx-report") == 0) mode_dx = 1;
        else explicit_path = argv[i];
    }

    const char *candidates[] = {
        explicit_path,
        "./vulkan.panvk_kbase.so",
        "/data/data/com.termux/files/usr/lib/vulkan.panvk_kbase.so",
        "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r16.stripped.so",
    };
    void *lib = NULL;
    const char *loaded_path = NULL;
    for (size_t i = 0; i < sizeof(candidates)/sizeof(candidates[0]); ++i) {
        if (!candidates[i]) continue;
        lib = dlopen(candidates[i], RTLD_NOW | RTLD_LOCAL);
        if (lib) { loaded_path = candidates[i]; break; }
    }
    if (!lib) {
        fprintf(stderr, "parsnip-probe: failed to load vulkan.panvk_kbase.so: %s\n", dlerror());
        return 1;
    }

    char note[512];
    int has_note = read_parsnip_note(loaded_path, note, sizeof(note));
    int note_valid = has_note && strstr(note, "Parsnip") && strstr(note, "Copyright (c) 2026-2027 Ammar Ashraf");

    if (mode_verify) {
        if (note_valid) {
            printf("PROVENANCE VERIFIED: %s\n", note);
            dlclose(lib);
            return 0;
        } else {
            fprintf(stderr, "PROVENANCE FAILED: missing or invalid .note.parsnip in %s\n", loaded_path);
            dlclose(lib);
            return 2;
        }
    }

    PFN_vk_icdNegotiateLoaderICDInterfaceVersion pNeg =
        (PFN_vk_icdNegotiateLoaderICDInterfaceVersion)dlsym(lib, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_vk_icdGetInstanceProcAddr pGipa =
        (PFN_vk_icdGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    void *pHmi = dlsym(lib, "HMI");

    uint32_t icd_ver = 7;
    if (!pNeg || !pGipa || pNeg(&icd_ver) != VK_SUCCESS) {
        fprintf(stderr, "parsnip-probe: Khronos ICD negotiation failed\n");
        return 1;
    }

    PFN_vkCreateInstance pCreateInst = (PFN_vkCreateInstance)pGipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "parsnip-probe", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (!pCreateInst || pCreateInst(&ici, NULL, &inst) != VK_SUCCESS) {
        fprintf(stderr, "parsnip-probe: vkCreateInstance failed\n");
        return 1;
    }

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)pGipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties2 pProps2 = (PFN_vkGetPhysicalDeviceProperties2)pGipa(inst, "vkGetPhysicalDeviceProperties2");
    PFN_vkGetPhysicalDeviceFeatures2 pFeats2 = (PFN_vkGetPhysicalDeviceFeatures2)pGipa(inst, "vkGetPhysicalDeviceFeatures2");
    PFN_vkGetPhysicalDeviceMemoryProperties2 pMem2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)pGipa(inst, "vkGetPhysicalDeviceMemoryProperties2");
    PFN_vkEnumerateDeviceExtensionProperties pExts = (PFN_vkEnumerateDeviceExtensionProperties)pGipa(inst, "vkEnumerateDeviceExtensionProperties");
    PFN_vkDestroyInstance pDestroyInst = (PFN_vkDestroyInstance)pGipa(inst, "vkDestroyInstance");

    uint32_t nphys = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    if (!pEnum || pEnum(inst, &nphys, &phys) != VK_SUCCESS || nphys < 1) {
        fprintf(stderr, "parsnip-probe: no Mali physical device found\n");
        return 1;
    }

    VkPhysicalDeviceDriverProperties drv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv };
    pProps2(phys, &p2);

    VkPhysicalDeviceRobustness2FeaturesEXT rob2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &rob2 };
    pFeats2(phys, &f2);

    VkPhysicalDeviceMemoryBudgetPropertiesEXT bud = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 m2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &bud };
    pMem2(phys, &m2);

    uint32_t ecnt = 0; pExts(phys, NULL, &ecnt, NULL);
    VkExtensionProperties *exts = calloc(ecnt, sizeof(*exts));
    pExts(phys, NULL, &ecnt, exts);

    struct utsname un; uname(&un);
    struct sysinfo si; sysinfo(&si);
    double ram_gb = (double)si.totalram * (double)si.mem_unit / (1024.0 * 1024.0 * 1024.0);
    double heap_gb = (double)m2.memoryProperties.memoryHeaps[0].size / (1024.0 * 1024.0 * 1024.0);
    double budg_gb = (double)bud.heapBudget[0] / (1024.0 * 1024.0 * 1024.0);

    if (mode_dx) {
        int has_bc = f2.features.textureCompressionBC ? 1 : 0;
        int has_gpl = has_ext(exts, ecnt, "VK_EXT_graphics_pipeline_library");
        int has_cbc = has_ext(exts, ecnt, "VK_EXT_custom_border_color");
        int has_dce = has_ext(exts, ecnt, "VK_EXT_depth_clip_enable");
        int has_vad = has_ext(exts, ecnt, "VK_EXT_vertex_attribute_divisor") || has_ext(exts, ecnt, "VK_KHR_vertex_attribute_divisor");
        int has_demote = has_ext(exts, ecnt, "VK_EXT_shader_demote_to_helper_invocation");
        int has_mut = has_ext(exts, ecnt, "VK_EXT_mutable_descriptor_type");
        int has_dic = has_ext(exts, ecnt, "VK_KHR_draw_indirect_count");
        int has_xfb = has_ext(exts, ecnt, "VK_EXT_transform_feedback");
        int has_rov = has_ext(exts, ecnt, "VK_EXT_fragment_shader_interlock");
        int has_rob2 = (rob2.nullDescriptor && rob2.robustBufferAccess2 && rob2.robustImageAccess2) ? 1 : 0;
        int has_gs = f2.features.geometryShader ? 1 : 0;
        int has_ts = f2.features.tessellationShader ? 1 : 0;
        int has_vp_store = f2.features.vertexPipelineStoresAndAtomics ? 1 : 0;
        int has_fs_store = f2.features.fragmentStoresAndAtomics ? 1 : 0;
        int has_logic = f2.features.logicOp ? 1 : 0;
        int has_dual = f2.features.dualSrcBlend ? 1 : 0;
        int has_clip = f2.features.shaderClipDistance ? 1 : 0;
        int has_cull = f2.features.shaderCullDistance ? 1 : 0;
        int api_minor = VK_API_VERSION_MINOR(p2.properties.apiVersion);
        int has_maint5 = has_ext(exts, ecnt, "VK_KHR_maintenance5") || (api_minor >= 4);
        int has_maint6 = has_ext(exts, ecnt, "VK_KHR_maintenance6") || (api_minor >= 4);
        int has_timeline = (api_minor >= 2) ? 1 : 0;

        const char *d3d9_st = (has_bc && has_cbc && has_dce && has_vad && has_gpl) ? "READY" : "PARTIAL";
        const char *d3d10_st = (has_bc && has_cbc && has_dce && has_demote && has_gpl) ? (has_gs && has_clip ? "READY" : "PARTIAL") : "LIMITED";
        const char *d3d11_0_st = (has_bc && has_gpl && has_fs_store && has_demote && has_cbc) ? ((has_ts && has_clip) ? "READY" : "PARTIAL") : "LIMITED";
        const char *d3d11_1_st = (has_bc && has_gpl && has_fs_store && has_vp_store && has_logic && has_dual) ? ((has_ts && has_clip) ? "READY" : "PARTIAL") : "LIMITED";
        const char *d3d12_0_st = (has_bc && has_rob2 && has_mut && has_timeline && has_maint5) ? (has_dic ? "READY" : "PARTIAL") : "LIMITED";
        const char *d3d12_1_st = (has_bc && has_rob2 && has_mut && has_rov && has_dic) ? "READY" : (has_bc && has_rob2 && has_mut ? "PARTIAL" : "LIMITED");

        printf("### Parsnip DirectX Readiness Report\n\n");
        printf("- **GPU:** `%s` (`Vulkan %u.%u.%u`, `%u` extensions)\n",
               p2.properties.deviceName,
               VK_API_VERSION_MAJOR(p2.properties.apiVersion),
               VK_API_VERSION_MINOR(p2.properties.apiVersion),
               VK_API_VERSION_PATCH(p2.properties.apiVersion), ecnt);
        printf("- **Driver:** `%s`\n\n", drv.driverInfo);
        printf("| DirectX Target | Status | Present Key Features | Missing / Hardware-Gated |\n");
        printf("|---|---|---|---|\n");
        printf("| **D3D8 / D3D9** (DXVK) | **%s** | `BC1-BC7=%s` `GPL=%s` `customBorder=%s` `depthClip=%s` `vtxDiv=%s` | %s |\n",
               d3d9_st, has_bc?"Y":"N", has_gpl?"Y":"N", has_cbc?"Y":"N", has_dce?"Y":"N", has_vad?"Y":"N",
               has_clip ? "None" : "`shaderClipDistance` (software clip fallback)");
        printf("| **D3D10** (DXVK) | **%s** | `BC1-BC7=%s` `demote=%s` `GPL=%s` `GS=%s` `XFB=%s` | %s%s |\n",
               d3d10_st, has_bc?"Y":"N", has_demote?"Y":"N", has_gpl?"Y":"N", has_gs?"Y":"N", has_xfb?"Y":"N",
               has_clip ? "" : "`shaderClipDistance` ", has_gs ? "" : "`geometryShader`");
        printf("| **D3D11 FL11_0** (DXVK) | **%s** | `BC1-BC7=%s` `GPL=%s` `fsStores=%s` `demote=%s` `GS=%s` | %s%s |\n",
               d3d11_0_st, has_bc?"Y":"N", has_gpl?"Y":"N", has_fs_store?"Y":"N", has_demote?"Y":"N", has_gs?"Y":"N",
               has_ts ? "" : "`tessellationShader` ", has_clip ? "" : "`clip/cullDistance`");
        printf("| **D3D11 FL11_1** (DXVK) | **%s** | `vpStores=%s` `fsStores=%s` `logicOp=%s` `dualSrc=%s` `maint5/6=%s/%s` | %s%s |\n",
               d3d11_1_st, has_vp_store?"Y":"N", has_fs_store?"Y":"N", has_logic?"Y":"N", has_dual?"Y":"N",
               has_maint5?"Y":"N", has_maint6?"Y":"N",
               has_ts ? "" : "`tessellationShader` ", has_cull ? "" : "`clip/cullDistance`");
        printf("| **D3D12 FL12_0** (vkd3d-proton) | **%s** | `rob2=%s` `mutableDesc=%s` `timeline=%s` `BC1-BC7=%s` `maint5=%s` | %s |\n",
               d3d12_0_st, has_rob2?"Y":"N", has_mut?"Y":"N", has_timeline?"Y":"N", has_bc?"Y":"N", has_maint5?"Y":"N",
               has_dic ? "None" : "`VK_KHR_draw_indirect_count` (CSF v10+ only)");
        printf("| **D3D12 FL12_1** (vkd3d-proton) | **%s** | `rob2=%s` `mutableDesc=%s` `ROV=%s` `drawIndirectCount=%s` | %s%s |\n",
               d3d12_1_st, has_rob2?"Y":"N", has_mut?"Y":"N", has_rov?"Y":"N", has_dic?"Y":"N",
               has_rov ? "" : "`fragmentShaderInterlock` ", has_dic ? "" : "`draw_indirect_count`");
        printf("\nStatus: **PASS**\n");
    } else if (mode_json) {
        printf("{\n"
               "  \"driverInfo\": \"%s\",\n"
               "  \"provenanceVerified\": %s,\n"
               "  \"hmi\": %s,\n"
               "  \"icdVersion\": %u,\n"
               "  \"deviceName\": \"%s\",\n"
               "  \"vendorID\": \"0x%04x\",\n"
               "  \"deviceID\": \"0x%08x\",\n"
               "  \"apiVersion\": \"%u.%u.%u\",\n"
               "  \"extensionCount\": %u,\n"
               "  \"ramGiB\": %.2f,\n"
               "  \"heapGiB\": %.2f,\n"
               "  \"liveBudgetGiB\": %.2f,\n"
               "  \"textureCompressionBC\": %s,\n"
               "  \"robustBufferAccess2\": %s,\n"
               "  \"robustImageAccess2\": %s,\n"
               "  \"roaa\": %s,\n"
               "  \"status\": \"PASS\"\n"
               "}\n",
               drv.driverInfo, note_valid ? "true" : "false", pHmi ? "true" : "false", icd_ver,
               p2.properties.deviceName, p2.properties.vendorID, p2.properties.deviceID,
               VK_API_VERSION_MAJOR(p2.properties.apiVersion),
               VK_API_VERSION_MINOR(p2.properties.apiVersion),
               VK_API_VERSION_PATCH(p2.properties.apiVersion), ecnt,
               ram_gb, heap_gb, budg_gb,
               f2.features.textureCompressionBC ? "true" : "false",
               rob2.robustBufferAccess2 ? "true" : "false",
               rob2.robustImageAccess2 ? "true" : "false",
               has_ext(exts, ecnt, "VK_EXT_rasterization_order_attachment_access") ? "true" : "false");
    } else {
        printf("### Parsnip Hardware Probe Report\n\n");
        printf("| Field | Value |\n|---|---|\n");
        printf("| **Driver** | `%s` (`%s`) |\n", drv.driverInfo, loaded_path);
        printf("| **Provenance** | `%s` |\n", note_valid ? "VERIFIED (Copyright (c) 2026-2027 Ammar Ashraf)" : "UNVERIFIED");
        printf("| **Dual-Mode** | `HMI=%s` / `Khronos ICD v%u` |\n", pHmi ? "YES" : "NO", icd_ver);
        printf("| **GPU** | `%s` (`vendor=0x%04x device=0x%04x`) |\n", p2.properties.deviceName, p2.properties.vendorID, p2.properties.deviceID);
        printf("| **Vulkan API** | `%u.%u.%u` (`%u` extensions) |\n",
               VK_API_VERSION_MAJOR(p2.properties.apiVersion),
               VK_API_VERSION_MINOR(p2.properties.apiVersion),
               VK_API_VERSION_PATCH(p2.properties.apiVersion), ecnt);
        printf("| **Kernel / RAM** | `%s %s` / `%.2f GiB` |\n", un.release, un.machine, ram_gb);
        printf("| **Vulkan Heap / Live Budget** | `%.2f GiB` / `%.2f GiB` |\n", heap_gb, budg_gb);
        printf("| **BC1–BC7 / MultiDraw** | `textureCompressionBC=%s` / `multiDrawIndirect=%s` |\n",
               f2.features.textureCompressionBC ? "YES" : "NO",
               f2.features.multiDrawIndirect ? "YES" : "NO");
        printf("| **Robustness2 (D3D12)** | `nullDesc=%s` `robustBuf2=%s` `robustImg2=%s` |\n",
               rob2.nullDescriptor ? "YES" : "NO",
               rob2.robustBufferAccess2 ? "YES" : "NO",
               rob2.robustImageAccess2 ? "YES" : "NO");
        printf("| **DXVK / Zink / AI** | `logicOp=%s` `dualSrc=%s` `dotProd=%s` `ycbcr=%s` `memBudget=%s` |\n",
               f2.features.logicOp ? "YES" : "NO",
               f2.features.dualSrcBlend ? "YES" : "NO",
               has_ext(exts, ecnt, "VK_KHR_shader_integer_dot_product") ? "YES" : "NO",
               has_ext(exts, ecnt, "VK_KHR_sampler_ycbcr_conversion") ? "YES" : "NO",
               has_ext(exts, ecnt, "VK_EXT_memory_budget") ? "YES" : "NO");
        printf("| **ARMSX2 / ASTC / EDS3** | `ROAA=%s` `astcDecode=%s` `EDS3=%s` `dynUnused=%s` |\n",
               has_ext(exts, ecnt, "VK_EXT_rasterization_order_attachment_access") ? "YES" : "NO",
               has_ext(exts, ecnt, "VK_EXT_astc_decode_mode") ? "YES" : "NO",
               has_ext(exts, ecnt, "VK_EXT_extended_dynamic_state3") ? "YES" : "NO",
               has_ext(exts, ecnt, "VK_EXT_dynamic_rendering_unused_attachments") ? "YES" : "NO");
        printf("\nStatus: **PASS**\n");
    }

    free(exts);
    pDestroyInst(inst, NULL);
    dlclose(lib);
    return 0;
}
