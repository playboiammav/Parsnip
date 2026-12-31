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
    const char *drv = argc > 1 ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r10.stripped.so";
    void *h = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }

    hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(h, HAL_MODULE_INFO_SYM_AS_STR);
    if (!hmi) { fprintf(stderr, "HMI missing\n"); return 1; }
    hwvulkan_device_t *hwdev = NULL;
    if (hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, (hw_device_t **)&hwdev) != 0) {
        fprintf(stderr, "HMI open failed\n"); return 1;
    }

    PFN_vkGetInstanceProcAddr gipa = hwdev->GetInstanceProcAddr;
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "ParsnipR10", .apiVersion = VK_MAKE_API_VERSION(0, 1, 4, 0) };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(hwdev->CreateInstance(&ici, NULL, &inst));

    #define IPROC(n) PFN_##n p_##n = (PFN_##n)gipa(inst, #n)
    IPROC(vkDestroyInstance);
    IPROC(vkEnumeratePhysicalDevices);
    IPROC(vkGetPhysicalDeviceProperties2);
    IPROC(vkGetPhysicalDeviceMemoryProperties);

    uint32_t pcount = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(p_vkEnumeratePhysicalDevices(inst, &pcount, &phys));

    VkPhysicalDeviceDriverProperties drv_props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 props2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv_props };
    p_vkGetPhysicalDeviceProperties2(phys, &props2);

    VkPhysicalDeviceMemoryProperties mp;
    p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    double heap_gib = (double)mp.memoryHeaps[0].size / (1024.0 * 1024.0 * 1024.0);

    printf("[R10 HUD]   deviceName=\"%s\" | driverInfo=\"%s\" | API=%u.%u.%u\n",
           props2.properties.deviceName, drv_props.driverInfo,
           VK_API_VERSION_MAJOR(props2.properties.apiVersion),
           VK_API_VERSION_MINOR(props2.properties.apiVersion),
           VK_API_VERSION_PATCH(props2.properties.apiVersion));
    printf("[R10 HEAP]  heap[0]=%.2f GiB (%llu MiB) [PARSNIP_HEAP_PERCENT=%s]\n",
           heap_gib, (unsigned long long)(mp.memoryHeaps[0].size >> 20),
           getenv("PARSNIP_HEAP_PERCENT") ? getenv("PARSNIP_HEAP_PERCENT") : "auto-tier");

    int ok = (strstr(drv_props.driverInfo, "Parsnip v8.0-r10") != NULL) &&
             (VK_API_VERSION_MAJOR(props2.properties.apiVersion) == 1) &&
             (VK_API_VERSION_MINOR(props2.properties.apiVersion) == 4) &&
             (heap_gib >= 2.0);
    p_vkDestroyInstance(inst, NULL);
    printf("R10 UNIVERSAL VERIFICATION: %s\n", ok ? "ALL PASS" : "FAIL");
    return ok ? 0 : 1;
}
