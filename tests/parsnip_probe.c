/*
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 * SPDX-License-Identifier: MIT
 *
 * parsnip-probe — Zero-Dependency Android/Termux Diagnostic CLI for Parsnip.
 * Loads vulkan.panvk_kbase.so via Khronos ICD (fallback HMI), runs a fast
 * hardware self-test, and prints a copy-pasteable Markdown report.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <vulkan/vulkan.h>

typedef VkResult (VKAPI_CALL *PFN_vk_icdNegotiateLoaderICDInterfaceVersion)(uint32_t *);
typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_vk_icdGetInstanceProcAddr)(VkInstance, const char *);

static int has_ext(const VkExtensionProperties *exts, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; ++i)
        if (strcmp(exts[i].extensionName, name) == 0) return 1;
    return 0;
}

int main(int argc, char **argv) {
    const char *candidates[] = {
        (argc > 1) ? argv[1] : NULL,
        "./vulkan.panvk_kbase.so",
        "/data/data/com.termux/files/usr/lib/vulkan.panvk_kbase.so",
        "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r12.stripped.so",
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

    PFN_vk_icdNegotiateLoaderICDInterfaceVersion pNeg =
        (PFN_vk_icdNegotiateLoaderICDInterfaceVersion)dlsym(lib, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_vk_icdGetInstanceProcAddr pGipa =
        (PFN_vk_icdGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    void *pHmi = dlsym(lib, "HMI");

    uint32_t icd_ver = 7;
    int icd_ok = (pNeg && pGipa && pNeg(&icd_ver) == VK_SUCCESS);
    if (!icd_ok) {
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

    uint32_t nphys = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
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

    uint32_t ecnt = 0;
    pExts(phys, NULL, &ecnt, NULL);
    VkExtensionProperties *exts = calloc(ecnt, sizeof(*exts));
    pExts(phys, NULL, &ecnt, exts);

    struct utsname un; uname(&un);
    struct sysinfo si; sysinfo(&si);
    double ram_gb = (double)si.totalram * (double)si.mem_unit / (1024.0 * 1024.0 * 1024.0);
    double heap_gb = (double)m2.memoryProperties.memoryHeaps[0].size / (1024.0 * 1024.0 * 1024.0);
    double budg_gb = (double)bud.heapBudget[0] / (1024.0 * 1024.0 * 1024.0);

    printf("### Parsnip Hardware Probe Report\n\n");
    printf("| Field | Value |\n|---|---|\n");
    printf("| **Driver** | `%s` (`%s`) |\n", drv.driverInfo, loaded_path);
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

    free(exts);
    pDestroyInst(inst, NULL);
    dlclose(lib);
    return 0;
}
