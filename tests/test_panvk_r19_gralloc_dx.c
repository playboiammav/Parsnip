/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Suite 20: Real-Silicon Gralloc4/5 AHardwareBuffer + DXVK/vkd3d-proton Gate Verification
 *   1. Allocates a real Android AHardwareBuffer (64x64 RGBA8), imports it via
 *      VK_ANDROID_external_memory_android_hardware_buffer, clears it to exact
 *      MAGENTA (255,0,255,255) on Mali-G57 MC2, locks on CPU, and verifies pixels.
 *   2. Queries live Vulkan 1.1/1.2/1.4 + Robustness2 + Extension structs and verifies
 *      every vkd3d-proton (device.c) hard gate & DXVK (dxvk_adapter) core requirement.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

typedef struct AHardwareBuffer AHardwareBuffer;
typedef struct {
    uint32_t width, height, layers, format;
    uint64_t usage;
    uint32_t stride, rfu0, rfu1;
} AHBDesc;

typedef int (*PFN_AHB_alloc)(const AHBDesc *, AHardwareBuffer **);
typedef void (*PFN_AHB_release)(AHardwareBuffer *);
typedef int (*PFN_AHB_lock)(AHardwareBuffer *, uint64_t, int32_t, const void *, void **);
typedef int (*PFN_AHB_unlock)(AHardwareBuffer *, int32_t *);
typedef void (*PFN_AHB_describe)(const AHardwareBuffer *, AHBDesc *);
typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_gipa)(VkInstance, const char *);

static int has_ext(const VkExtensionProperties *exts, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; ++i)
        if (strcmp(exts[i].extensionName, name) == 0) return 1;
    return 0;
}

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r19.stripped.so";

    void *nw = dlopen("/system/lib64/libnativewindow.so", RTLD_NOW | RTLD_LOCAL);
    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!nw || !lib) { fprintf(stderr, "dlopen failed: nw=%p lib=%p\n", nw, lib); return 1; }

    PFN_AHB_alloc pAHBAlloc = (PFN_AHB_alloc)dlsym(nw, "AHardwareBuffer_allocate");
    PFN_AHB_release pAHBRelease = (PFN_AHB_release)dlsym(nw, "AHardwareBuffer_release");
    PFN_AHB_lock pAHBLock = (PFN_AHB_lock)dlsym(nw, "AHardwareBuffer_lock");
    PFN_AHB_unlock pAHBUnlock = (PFN_AHB_unlock)dlsym(nw, "AHardwareBuffer_unlock");
    PFN_AHB_describe pAHBDesc = (PFN_AHB_describe)dlsym(nw, "AHardwareBuffer_describe");
    PFN_gipa gipa = (PFN_gipa)dlsym(lib, "vk_icdGetInstanceProcAddr");
    if (!pAHBAlloc || !gipa) { fprintf(stderr, "missing symbols\n"); return 1; }

    PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "r19_gralloc_dx", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCI(&ici, NULL, &inst) != VK_SUCCESS) { fprintf(stderr, "vkCreateInstance failed\n"); return 1; }

#define GI(fn) PFN_##fn p_##fn = (PFN_##fn)gipa(inst, #fn)
    GI(vkDestroyInstance); GI(vkEnumeratePhysicalDevices);
    GI(vkGetPhysicalDeviceFeatures2); GI(vkEnumerateDeviceExtensionProperties);
    GI(vkCreateDevice); GI(vkGetDeviceProcAddr);

    uint32_t nphys = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    p_vkEnumeratePhysicalDevices(inst, &nphys, &phys);

    /* 1. Verify ALL 6 vkd3d-proton device.c hard gates + DXVK adapter checks */
    VkPhysicalDeviceVulkan11Features f11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f11 };
    VkPhysicalDeviceVulkan14Features f14 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES, .pNext = &f12 };
    VkPhysicalDeviceRobustness2FeaturesEXT rob2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT, .pNext = &f14 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &rob2 };
    p_vkGetPhysicalDeviceFeatures2(phys, &f2);

    uint32_t ecnt = 0; p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ecnt, NULL);
    VkExtensionProperties *exts = calloc(ecnt, sizeof(*exts));
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ecnt, exts);

    int vkd3d_ok = f12.samplerMirrorClampToEdge &&
                   rob2.robustBufferAccess2 && rob2.robustImageAccess2 && rob2.nullDescriptor &&
                   f11.shaderDrawParameters &&
                   (f14.pushDescriptor || has_ext(exts, ecnt, "VK_KHR_push_descriptor")) &&
                   f14.maintenance5 && f14.maintenance6 &&
                   has_ext(exts, ecnt, "VK_EXT_mutable_descriptor_type");
    int dxvk_ok = f2.features.textureCompressionBC &&
                  has_ext(exts, ecnt, "VK_EXT_graphics_pipeline_library") &&
                  has_ext(exts, ecnt, "VK_EXT_memory_budget") &&
                  has_ext(exts, ecnt, "VK_EXT_custom_border_color") &&
                  has_ext(exts, ecnt, "VK_EXT_depth_clip_enable") &&
                  has_ext(exts, ecnt, "VK_EXT_vertex_attribute_divisor");
    printf("[R19 DXVK/vkd3d Gates] vkd3d_core6=%s (mirror=%d rob2=%d/%d/%d drawP=%d pushD=%d m5=%d m6=%d) dxvk_core=%s -> %s\n",
           vkd3d_ok ? "OK" : "FAIL",
           f12.samplerMirrorClampToEdge, rob2.robustBufferAccess2, rob2.robustImageAccess2, rob2.nullDescriptor,
           f11.shaderDrawParameters, f14.pushDescriptor, f14.maintenance5, f14.maintenance6,
           dxvk_ok ? "OK" : "FAIL", (vkd3d_ok && dxvk_ok) ? "PASS" : "FAIL");

    /* 2. Real Android Gralloc4/5 AHardwareBuffer import + GPU clear + CPU readback */
    const char *dev_exts[] = {
        VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
        VK_KHR_SAMPLER_YCBCR_CONVERSION_EXTENSION_NAME,
        VK_KHR_MAINTENANCE1_EXTENSION_NAME,
        VK_KHR_BIND_MEMORY_2_EXTENSION_NAME,
        VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME,
        VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME,
        VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME,
    };
    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &qprio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .enabledExtensionCount = 8, .ppEnabledExtensionNames = dev_exts };
    VkDevice dev = VK_NULL_HANDLE;
    if (p_vkCreateDevice(phys, &dci, NULL, &dev) != VK_SUCCESS) { fprintf(stderr, "vkCreateDevice failed\n"); return 1; }

#define GD(fn) PFN_##fn p_##fn = (PFN_##fn)p_vkGetDeviceProcAddr(dev, #fn)
    GD(vkDestroyDevice); GD(vkGetDeviceQueue); GD(vkQueueSubmit); GD(vkQueueWaitIdle);
    GD(vkCreateCommandPool); GD(vkDestroyCommandPool); GD(vkAllocateCommandBuffers);
    GD(vkBeginCommandBuffer); GD(vkEndCommandBuffer);
    GD(vkCreateImage); GD(vkDestroyImage); GD(vkBindImageMemory);
    GD(vkAllocateMemory); GD(vkFreeMemory);
    GD(vkCmdPipelineBarrier); GD(vkCmdClearColorImage);
    GD(vkGetAndroidHardwareBufferPropertiesANDROID);

    AHBDesc desc = { .width = 64, .height = 64, .layers = 1, .format = 1 /* RGBA8888 */,
                     .usage = (1ULL << 8) | (1ULL << 9) | (1ULL << 1) | (1ULL << 5) /* GPU_SAMPLED|COLOR_OUT|CPU_R|CPU_W */ };
    AHardwareBuffer *ahb = NULL;
    if (pAHBAlloc(&desc, &ahb) != 0 || !ahb) { fprintf(stderr, "AHardwareBuffer_allocate failed\n"); return 1; }
    pAHBDesc(ahb, &desc);

    VkAndroidHardwareBufferPropertiesANDROID ahb_props = { .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID };
    p_vkGetAndroidHardwareBufferPropertiesANDROID(dev, ahb, &ahb_props);

    VkExternalMemoryImageCreateInfo emici = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID };
    VkImageCreateInfo imci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = &emici, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {64, 64, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT };
    VkImage img = VK_NULL_HANDLE;
    p_vkCreateImage(dev, &imci, NULL, &img);

    uint32_t mtype = 0;
    while (mtype < 32 && !(ahb_props.memoryTypeBits & (1u << mtype))) mtype++;
    VkMemoryDedicatedAllocateInfo mdai = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = img };
    VkImportAndroidHardwareBufferInfoANDROID iahb = { .sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID, .pNext = &mdai, .buffer = ahb };
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &iahb, .allocationSize = ahb_props.allocationSize, .memoryTypeIndex = mtype };
    VkDeviceMemory mem = VK_NULL_HANDLE;
    p_vkAllocateMemory(dev, &mai, NULL, &mem);
    p_vkBindImageMemory(dev, img, mem, 0);

    VkQueue q = VK_NULL_HANDLE; p_vkGetDeviceQueue(dev, 0, 0, &q);
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0 };
    VkCommandPool pool = VK_NULL_HANDLE; p_vkCreateCommandPool(dev, &cpci, NULL, &pool);
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cmd = VK_NULL_HANDLE; p_vkAllocateCommandBuffers(dev, &cbai, &cmd);

    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    p_vkBeginCommandBuffer(cmd, &bi);
    VkImageMemoryBarrier bar = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .image = img, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1} };
    p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &bar);
    VkClearColorValue mag = { .float32 = {1.0f, 0.0f, 1.0f, 1.0f} };
    VkImageSubresourceRange rng = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    p_vkCmdClearColorImage(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &mag, 1, &rng);
    p_vkEndCommandBuffer(cmd);
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE);
    p_vkQueueWaitIdle(q);

    void *ptr = NULL;
    int ahb_ok = 0;
    if (pAHBLock(ahb, (1ULL << 1), -1, NULL, &ptr) == 0 && ptr) {
        uint8_t *px0 = (uint8_t *)ptr;
        uint8_t *pxc = px0 + (32 * desc.stride + 32) * 4;
        ahb_ok = (px0[0]==255 && px0[1]==0 && px0[2]==255 && px0[3]==255) &&
                 (pxc[0]==255 && pxc[1]==0 && pxc[2]==255 && pxc[3]==255);
        printf("[R19 Gralloc4/5 AHB] stride=%u px0=(%u,%u,%u,%u) center=(%u,%u,%u,%u) -> %s\n",
               desc.stride, px0[0],px0[1],px0[2],px0[3], pxc[0],pxc[1],pxc[2],pxc[3],
               ahb_ok ? "PASS" : "FAIL");
        pAHBUnlock(ahb, NULL);
    }

    p_vkDestroyCommandPool(dev, pool, NULL);
    p_vkDestroyImage(dev, img, NULL);
    p_vkFreeMemory(dev, mem, NULL);
    p_vkDestroyDevice(dev, NULL);
    p_vkDestroyInstance(inst, NULL);
    pAHBRelease(ahb);
    free(exts);
    dlclose(lib); dlclose(nw);

    int ok = vkd3d_ok && dxvk_ok && ahb_ok;
    printf("SUITE20_R19_GRALLOC_DX: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
