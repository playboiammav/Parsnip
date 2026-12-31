/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 */
#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <hardware/hwvulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define CHECK_VK(call) do { \
    VkResult _r = (call); \
    if (_r != VK_SUCCESS) { \
        fprintf(stderr, "VK ERROR %d at %s:%d (%s)\n", _r, __FILE__, __LINE__, #call); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv) {
    const char *drv = argc > 1 ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r7.stripped.so";
    void *h = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }

    hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(h, HAL_MODULE_INFO_SYM_AS_STR);
    if (!hmi) { fprintf(stderr, "HMI missing\n"); return 1; }
    hwvulkan_device_t *hwdev = NULL;
    if (hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, (hw_device_t **)&hwdev) != 0) {
        fprintf(stderr, "HMI open failed\n"); return 1;
    }

    PFN_vkGetInstanceProcAddr gipa = hwdev->GetInstanceProcAddr;
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "ParsnipR7Universal",
        .apiVersion = VK_MAKE_API_VERSION(0, 1, 4, 0),
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
    };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(hwdev->CreateInstance(&ici, NULL, &inst));

    #define IPROC(n) PFN_##n p_##n = (PFN_##n)gipa(inst, #n)
    IPROC(vkDestroyInstance);
    IPROC(vkEnumeratePhysicalDevices);
    IPROC(vkGetPhysicalDeviceProperties2);
    IPROC(vkGetPhysicalDeviceFeatures2);
    IPROC(vkGetPhysicalDeviceMemoryProperties);
    IPROC(vkGetPhysicalDeviceFormatProperties);
    IPROC(vkGetPhysicalDeviceQueueFamilyProperties);
    IPROC(vkCreateDevice);
    IPROC(vkGetDeviceProcAddr);

    uint32_t pcount = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(p_vkEnumeratePhysicalDevices(inst, &pcount, &phys));

    VkPhysicalDeviceDriverProperties drv_props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 props2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv_props };
    p_vkGetPhysicalDeviceProperties2(phys, &props2);

    VkPhysicalDeviceMemoryProperties mp;
    p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    double heap_gib = (double)mp.memoryHeaps[0].size / (1024.0 * 1024.0 * 1024.0);

    printf("[R7 HUD]    deviceName=\"%s\" | driverInfo=\"%s\" | API=%u.%u.%u\n",
           props2.properties.deviceName, drv_props.driverInfo,
           VK_API_VERSION_MAJOR(props2.properties.apiVersion),
           VK_API_VERSION_MINOR(props2.properties.apiVersion),
           VK_API_VERSION_PATCH(props2.properties.apiVersion));
    printf("[R7 HEAP]   heap[0]=%.2f GiB (%llu MiB) [PARSNIP_HEAP_PERCENT=%s]\n",
           heap_gib, (unsigned long long)(mp.memoryHeaps[0].size >> 20),
           getenv("PARSNIP_HEAP_PERCENT") ? getenv("PARSNIP_HEAP_PERCENT") : "0.75(default)");

    /* D3D12 / vkd3d-proton & Emulator Readiness Audit */
    VkPhysicalDeviceVulkan12Features vk12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceVulkan11Features vk11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &vk12 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &vk11 };
    p_vkGetPhysicalDeviceFeatures2(phys, &f2);

    VkFormatProperties fp_r5a1, fp_b5a1;
    p_vkGetPhysicalDeviceFormatProperties(phys, VK_FORMAT_R5G5B5A1_UNORM_PACK16, &fp_r5a1);
    p_vkGetPhysicalDeviceFormatProperties(phys, VK_FORMAT_B5G5R5A1_UNORM_PACK16, &fp_b5a1);

    printf("[R7 D3D12]  BDA=%s timelineSem=%s runtimeDescArr=%s nonUniformSamp=%s partBound=%s updUnused=%s\n",
           vk12.bufferDeviceAddress ? "YES" : "NO",
           vk12.timelineSemaphore ? "YES" : "NO",
           vk12.runtimeDescriptorArray ? "YES" : "NO",
           vk12.shaderSampledImageArrayNonUniformIndexing ? "YES" : "NO",
           vk12.descriptorBindingPartiallyBound ? "YES" : "NO",
           vk12.descriptorBindingUpdateUnusedWhilePending ? "YES" : "NO");
    printf("[R7 D3D12b] imagelessFB=%s sepDS=%s stdUBO=%s multiview=%s drawIndCnt=%s R5G5B5A1=%s B5G5R5A1=%s\n",
           vk12.imagelessFramebuffer ? "YES" : "NO",
           vk12.separateDepthStencilLayouts ? "YES" : "NO",
           vk12.uniformBufferStandardLayout ? "YES" : "NO",
           vk11.multiview ? "YES" : "NO",
           vk12.drawIndirectCount ? "YES" : "NO",
           (fp_r5a1.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) ? "YES" : "NO",
           (fp_b5a1.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) ? "YES" : "NO");

    /* Create Device -> triggers PARSNIP_LOG session write & allows atom auto-probe test */
    uint32_t qcount = 0;
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, NULL);
    VkQueueFamilyProperties *qprops = calloc(qcount, sizeof(*qprops));
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, qprops);
    uint32_t qfam = 0;
    for (uint32_t i = 0; i < qcount; i++) {
        if (qprops[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qfam = i; break; }
    }
    free(qprops);

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qfam, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateDevice(phys, &dci, NULL, &dev));

    PFN_vkDestroyDevice p_vkDestroyDevice = (PFN_vkDestroyDevice)p_vkGetDeviceProcAddr(dev, "vkDestroyDevice");
    p_vkDestroyDevice(dev, NULL);
    p_vkDestroyInstance(inst, NULL);

    int ok = (strstr(drv_props.driverInfo, "Parsnip v5.0-r7") != NULL) &&
             (heap_gib >= 2.0) &&
             vk12.bufferDeviceAddress && vk12.timelineSemaphore && vk12.runtimeDescriptorArray;
    printf("R7 UNIVERSAL VERIFICATION: %s\n", ok ? "ALL PASS" : "FAIL");
    return ok ? 0 : 1;
}
