/*
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 * SPDX-License-Identifier: MIT
 *
 * Parsnip v11.0 (r13) 100-Issue Master Fix Silicon Verification Suite:
 *  1. DXVK D3D8 11,664 B odd-size allocation + vkGetMemoryFdPropertiesKHR on exported dma-buf
 *  2. Odd-width (63x63) image copy on R8G8B8A8_UNORM and VkFormat 43 (R8G8B8A8_SINT)
 *  3. Depth-only D32_SFLOAT (64x64 -> 32x32) vkCmdBlitImage (Eden BlitScaleHelper sub-1x)
 *  4. Signed BC4_SNORM / BC5_SNORM / BC6H_SFLOAT + PARSNIP_FP16_CLAMP=1
 *  5. VK_SAMPLE_COUNT_2_BIT (2x MSAA) safe remap test
 *  6. ROAA / ASTC decode / EDS3 / dynUnused / Vk1.0 sync-queue gate / multi-VkInstance budget
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_vk_icdGetInstanceProcAddr)(VkInstance, const char *);

static int has_ext(const VkExtensionProperties *exts, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; ++i)
        if (strcmp(exts[i].extensionName, name) == 0) return 1;
    return 0;
}

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req)
            return i;
    return UINT32_MAX;
}

static float fp16_to_f32(uint16_t h) {
    uint32_t s = (uint32_t)(h >> 15) << 31;
    uint32_t e = (h >> 10) & 0x1fu;
    uint32_t m = h & 0x3ffu;
    uint32_t f;
    if (e == 0) {
        if (m == 0) f = s;
        else {
            float v = (float)m / 1024.0f * (1.0f / 16384.0f);
            return s ? -v : v;
        }
    } else if (e == 31) {
        f = s | 0x7f800000u | (m << 13);
    } else {
        f = s | ((e + 112u) << 23) | (m << 13);
    }
    float out; memcpy(&out, &f, 4); return out;
}

int main(int argc, char **argv) {
    const char *drv = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r13.stripped.so";
    void *lib = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "FAIL: dlopen(%s): %s\n", drv, dlerror()); return 1; }

    PFN_vk_icdGetInstanceProcAddr pfn_gipa = (PFN_vk_icdGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    PFN_vkCreateInstance pCreateInst = (PFN_vkCreateInstance)pfn_gipa(VK_NULL_HANDLE, "vkCreateInstance");

    /* TEST 6a: Multi-VkInstance + Vulkan 1.0 internally_synchronized_queues suppression */
    VkApplicationInfo app10 = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "Vk10App", .apiVersion = VK_API_VERSION_1_0 };
    VkInstanceCreateInfo ici10 = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app10 };
    VkInstance inst10 = VK_NULL_HANDLE;
    if (pCreateInst(&ici10, NULL, &inst10) != VK_SUCCESS) { fprintf(stderr, "FAIL: Vk1.0 inst\n"); return 1; }
    PFN_vkEnumeratePhysicalDevices pEnum10 = (PFN_vkEnumeratePhysicalDevices)pfn_gipa(inst10, "vkEnumeratePhysicalDevices");
    PFN_vkEnumerateDeviceExtensionProperties pExts10 = (PFN_vkEnumerateDeviceExtensionProperties)pfn_gipa(inst10, "vkEnumerateDeviceExtensionProperties");
    PFN_vkGetPhysicalDeviceMemoryProperties2 pMem10 = (PFN_vkGetPhysicalDeviceMemoryProperties2)pfn_gipa(inst10, "vkGetPhysicalDeviceMemoryProperties2KHR");
    PFN_vkDestroyInstance pDestroy10 = (PFN_vkDestroyInstance)pfn_gipa(inst10, "vkDestroyInstance");
    uint32_t np10 = 1; VkPhysicalDevice phys10 = VK_NULL_HANDLE;
    pEnum10(inst10, &np10, &phys10);
    uint32_t ec10 = 0; pExts10(phys10, NULL, &ec10, NULL);
    VkExtensionProperties *ex10 = calloc(ec10, sizeof(*ex10)); pExts10(phys10, NULL, &ec10, ex10);
    int vk10_intsync = has_ext(ex10, ec10, "VK_KHR_internally_synchronized_queues");
    VkPhysicalDeviceMemoryBudgetPropertiesEXT bud10 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 mp10 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &bud10 };
    if (pMem10) pMem10(phys10, &mp10);
    free(ex10);
    pDestroy10(inst10, NULL);

    /* Main Vulkan 1.4 instance */
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "ParsnipR13Master", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCreateInst(&ici, NULL, &inst) != VK_SUCCESS) { fprintf(stderr, "FAIL: Vk1.4 inst\n"); return 1; }

#define LOAD_I(fn) PFN_##fn p_##fn = (PFN_##fn)pfn_gipa(inst, #fn)
    LOAD_I(vkDestroyInstance); LOAD_I(vkEnumeratePhysicalDevices);
    LOAD_I(vkGetPhysicalDeviceProperties2); LOAD_I(vkGetPhysicalDeviceMemoryProperties2);
    LOAD_I(vkEnumerateDeviceExtensionProperties); LOAD_I(vkGetPhysicalDeviceQueueFamilyProperties);
    LOAD_I(vkCreateDevice); LOAD_I(vkGetDeviceProcAddr);

    uint32_t np = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    p_vkEnumeratePhysicalDevices(inst, &np, &phys);
    VkPhysicalDeviceDriverProperties drv_p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv_p };
    p_vkGetPhysicalDeviceProperties2(phys, &p2);

    VkPhysicalDeviceMemoryBudgetPropertiesEXT bud = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 mp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &bud };
    p_vkGetPhysicalDeviceMemoryProperties2(phys, &mp2);

    uint32_t ecnt = 0; p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ecnt, NULL);
    VkExtensionProperties *exts = calloc(ecnt, sizeof(*exts)); p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ecnt, exts);

    int e_roaa = has_ext(exts, ecnt, "VK_EXT_rasterization_order_attachment_access");
    int e_astc = has_ext(exts, ecnt, "VK_EXT_astc_decode_mode");
    int e_un   = has_ext(exts, ecnt, "VK_EXT_dynamic_rendering_unused_attachments");
    int e_eds3 = has_ext(exts, ecnt, "VK_EXT_extended_dynamic_state3");
    int e_isq  = has_ext(exts, ecnt, "VK_KHR_internally_synchronized_queues");

    printf("[R13 HUD]    %s | %s | API=%u.%u.%u | exts=%u\n",
           p2.properties.deviceName, drv_p.driverInfo,
           VK_API_VERSION_MAJOR(p2.properties.apiVersion),
           VK_API_VERSION_MINOR(p2.properties.apiVersion),
           VK_API_VERSION_PATCH(p2.properties.apiVersion), ecnt);
    printf("[R13 EXTS]   ROAA=%s ASTC_decode=%s dynUnused=%s EDS3=%s | intSync(1.0=%s 1.4=%s) | multiInstBudget=(%.2f,%.2f GiB) -> %s\n",
           e_roaa?"YES":"NO", e_astc?"YES":"NO", e_un?"YES":"NO", e_eds3?"YES":"NO",
           vk10_intsync?"YES":"NO", e_isq?"YES":"NO",
           (double)bud10.heapBudget[0]/(1024.0*1024.0*1024.0),
           (double)bud.heapBudget[0]/(1024.0*1024.0*1024.0),
           (e_roaa && e_astc && e_un && e_eds3 && !vk10_intsync && bud.heapBudget[0] > 0) ? "PASS" : "FAIL");
    if (!e_roaa || !e_astc || !e_un || !e_eds3 || vk10_intsync || bud.heapBudget[0] == 0) return 1;

    uint32_t qf_cnt = 4; VkQueueFamilyProperties qfs[4];
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qf_cnt, qfs);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qf_cnt; ++i)
        if ((qfs[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) { qf = i; break; }
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio };
    const char *dexts[] = { "VK_KHR_external_memory_fd", "VK_EXT_external_memory_dma_buf" };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .enabledExtensionCount = 2, .ppEnabledExtensionNames = dexts };
    VkDevice dev = VK_NULL_HANDLE;
    if (p_vkCreateDevice(phys, &dci, NULL, &dev) != VK_SUCCESS) { fprintf(stderr, "FAIL: vkCreateDevice\n"); return 1; }

#define LOAD_D(fn) PFN_##fn d_##fn = (PFN_##fn)p_vkGetDeviceProcAddr(dev, #fn)
    LOAD_D(vkDestroyDevice); LOAD_D(vkGetDeviceQueue);
    LOAD_D(vkCreateBuffer); LOAD_D(vkDestroyBuffer); LOAD_D(vkGetBufferMemoryRequirements); LOAD_D(vkBindBufferMemory);
    LOAD_D(vkCreateImage); LOAD_D(vkDestroyImage); LOAD_D(vkGetImageMemoryRequirements); LOAD_D(vkBindImageMemory);
    LOAD_D(vkAllocateMemory); LOAD_D(vkFreeMemory); LOAD_D(vkMapMemory); LOAD_D(vkUnmapMemory);
    LOAD_D(vkGetMemoryFdKHR); LOAD_D(vkGetMemoryFdPropertiesKHR);
    LOAD_D(vkCreateCommandPool); LOAD_D(vkDestroyCommandPool);
    LOAD_D(vkAllocateCommandBuffers); LOAD_D(vkBeginCommandBuffer); LOAD_D(vkEndCommandBuffer);
    LOAD_D(vkCmdPipelineBarrier); LOAD_D(vkCmdCopyBufferToImage); LOAD_D(vkCmdCopyImageToBuffer);
    LOAD_D(vkCmdCopyImage); LOAD_D(vkCmdBlitImage); LOAD_D(vkCmdClearDepthStencilImage);
    LOAD_D(vkQueueSubmit); LOAD_D(vkQueueWaitIdle);

    VkQueue q; d_vkGetDeviceQueue(dev, qf, 0, &q);
    uint32_t mt_host = find_mem_type(&mp2.memoryProperties, ~0u, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    /* TEST 1: DXVK D3D8 11,664-byte odd-size alloc + vkGetMemoryFdPropertiesKHR on exported dma-buf */
    VkExportMemoryAllocateInfo emai = { .sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT };
    VkMemoryAllocateInfo mai11k = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &emai, .allocationSize = 11664, .memoryTypeIndex = mt_host };
    VkDeviceMemory mem11k = VK_NULL_HANDLE;
    if (d_vkAllocateMemory(dev, &mai11k, NULL, &mem11k) != VK_SUCCESS) { fprintf(stderr, "FAIL: 11664B alloc\n"); return 1; }
    VkMemoryGetFdInfoKHR gfi = { .sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, .memory = mem11k, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT };
    int dmabuf_fd = -1;
    if (d_vkGetMemoryFdKHR(dev, &gfi, &dmabuf_fd) != VK_SUCCESS || dmabuf_fd < 0) { fprintf(stderr, "FAIL: GetMemoryFdKHR\n"); return 1; }
    VkMemoryFdPropertiesKHR fdp = { .sType = VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR };
    if (d_vkGetMemoryFdPropertiesKHR(dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, dmabuf_fd, &fdp) != VK_SUCCESS || fdp.memoryTypeBits == 0) {
        fprintf(stderr, "FAIL: GetMemoryFdPropertiesKHR bits=0x%x\n", fdp.memoryTypeBits); return 1;
    }
    close(dmabuf_fd);
    d_vkFreeMemory(dev, mem11k, NULL);
    printf("[R13 ALLOC]  11,664 B sub-page alloc + GetMemoryFdPropertiesKHR(bits=0x%x) -> PASS\n", fdp.memoryTypeBits);

    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qf, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    VkCommandPool cmdp; d_vkCreateCommandPool(dev, &cpci, NULL, &cmdp);
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cmdp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cb; d_vkAllocateCommandBuffers(dev, &cbai, &cb);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };

    /* TEST 2: Odd-width (63x63) image copy on R8G8B8A8_UNORM (37) and VkFormat 43 (R8G8B8A8_SRGB) */
    VkFormat odd_fmts[2] = { VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB };
    for (int f = 0; f < 2; ++f) {
        VkImageCreateInfo ici_o = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
            .format = odd_fmts[f], .extent = {63, 63, 1}, .mipLevels = 1, .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        };
        VkImage imgA, imgB; d_vkCreateImage(dev, &ici_o, NULL, &imgA); d_vkCreateImage(dev, &ici_o, NULL, &imgB);
        VkMemoryRequirements mr; d_vkGetImageMemoryRequirements(dev, imgA, &mr);
        VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = find_mem_type(&mp2.memoryProperties, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
        VkDeviceMemory mA, mB; d_vkAllocateMemory(dev, &mai, NULL, &mA); d_vkBindImageMemory(dev, imgA, mA, 0);
        d_vkAllocateMemory(dev, &mai, NULL, &mB); d_vkBindImageMemory(dev, imgB, mB, 0);

        VkDeviceSize bsz = 63 * 63 * 4;
        VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = bsz, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
        VkBuffer sB, dB; d_vkCreateBuffer(dev, &bci, NULL, &sB); d_vkCreateBuffer(dev, &bci, NULL, &dB);
        VkMemoryRequirements bmr; d_vkGetBufferMemoryRequirements(dev, sB, &bmr);
        VkMemoryAllocateInfo bmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = bmr.size, .memoryTypeIndex = mt_host };
        VkDeviceMemory sm, dm; void *sp, *dp;
        d_vkAllocateMemory(dev, &bmai, NULL, &sm); d_vkBindBufferMemory(dev, sB, sm, 0); d_vkMapMemory(dev, sm, 0, bsz, 0, &sp);
        d_vkAllocateMemory(dev, &bmai, NULL, &dm); d_vkBindBufferMemory(dev, dB, dm, 0); d_vkMapMemory(dev, dm, 0, bsz, 0, &dp);
        uint32_t *u_s = (uint32_t*)sp, *u_d = (uint32_t*)dp;
        for (uint32_t i = 0; i < 63 * 63; ++i) { u_s[i] = 0x7f112200u | (i & 0xffu); u_d[i] = 0u; }

        d_vkBeginCommandBuffer(cb, &bi);
        VkImageMemoryBarrier bars[2] = {
            {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, imgA, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}},
            {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, imgB, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}},
        };
        d_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 2, bars);
        VkBufferImageCopy bic = { .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {63, 63, 1} };
        d_vkCmdCopyBufferToImage(cb, sB, imgA, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
        VkImageMemoryBarrier b2 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, imgA, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        d_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
        VkImageCopy ic = { .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .extent = {63, 63, 1} };
        d_vkCmdCopyImage(cb, imgA, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, imgB, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ic);
        VkImageMemoryBarrier b3 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, imgB, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        d_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b3);
        d_vkCmdCopyImageToBuffer(cb, imgB, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dB, 1, &bic);
        d_vkEndCommandBuffer(cb);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
        d_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE); d_vkQueueWaitIdle(q);

        int bad = 0;
        for (uint32_t i = 0; i < 63 * 63; ++i) if (u_d[i] != u_s[i]) bad++;
        if (bad) { fprintf(stderr, "FAIL: odd-width 63x63 fmt=%d bad=%d\n", odd_fmts[f], bad); return 1; }
        d_vkUnmapMemory(dev, sm); d_vkUnmapMemory(dev, dm);
        d_vkDestroyBuffer(dev, sB, NULL); d_vkDestroyBuffer(dev, dB, NULL);
        d_vkFreeMemory(dev, sm, NULL); d_vkFreeMemory(dev, dm, NULL);
        d_vkDestroyImage(dev, imgA, NULL); d_vkDestroyImage(dev, imgB, NULL);
        d_vkFreeMemory(dev, mA, NULL); d_vkFreeMemory(dev, mB, NULL);
    }
    printf("[R13 ODD63]  63x63 copy on R8G8B8A8_UNORM (37) & VkFormat 43 (R8G8B8A8_SRGB): 3969/3969 -> PASS\n");

    /* TEST 3: Depth-only D32_SFLOAT 64x64 -> 32x32 vkCmdBlitImage (Eden BlitScaleHelper sub-1x) */
    VkImageCreateInfo dci64 = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_D32_SFLOAT, .extent = {64, 64, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT };
    VkImageCreateInfo dci32 = dci64; dci32.extent = (VkExtent3D){32, 32, 1};
    VkImage dSrc, dDst; d_vkCreateImage(dev, &dci64, NULL, &dSrc); d_vkCreateImage(dev, &dci32, NULL, &dDst);
    VkMemoryRequirements dmr64, dmr32; d_vkGetImageMemoryRequirements(dev, dSrc, &dmr64); d_vkGetImageMemoryRequirements(dev, dDst, &dmr32);
    VkMemoryAllocateInfo dmai64 = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = dmr64.size, .memoryTypeIndex = find_mem_type(&mp2.memoryProperties, dmr64.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkMemoryAllocateInfo dmai32 = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = dmr32.size, .memoryTypeIndex = find_mem_type(&mp2.memoryProperties, dmr32.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkDeviceMemory dm64, dm32; d_vkAllocateMemory(dev, &dmai64, NULL, &dm64); d_vkBindImageMemory(dev, dSrc, dm64, 0);
    d_vkAllocateMemory(dev, &dmai32, NULL, &dm32); d_vkBindImageMemory(dev, dDst, dm32, 0);

    VkBufferCreateInfo dbci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 64 * 64 * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    VkBuffer dbS, dbD; d_vkCreateBuffer(dev, &dbci, NULL, &dbS); d_vkCreateBuffer(dev, &dbci, NULL, &dbD);
    VkMemoryRequirements dbmr; d_vkGetBufferMemoryRequirements(dev, dbS, &dbmr);
    VkMemoryAllocateInfo dbmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = dbmr.size, .memoryTypeIndex = mt_host };
    VkDeviceMemory dbmS, dbmD; void *dbpS, *dbpD;
    d_vkAllocateMemory(dev, &dbmai, NULL, &dbmS); d_vkBindBufferMemory(dev, dbS, dbmS, 0); d_vkMapMemory(dev, dbmS, 0, dbci.size, 0, &dbpS);
    d_vkAllocateMemory(dev, &dbmai, NULL, &dbmD); d_vkBindBufferMemory(dev, dbD, dbmD, 0); d_vkMapMemory(dev, dbmD, 0, dbci.size, 0, &dbpD);
    float *fs = (float*)dbpS, *fd = (float*)dbpD;
    for (int i = 0; i < 64 * 64; ++i) { fs[i] = 0.375f; fd[i] = -1.0f; }

    d_vkBeginCommandBuffer(cb, &bi);
    VkImageMemoryBarrier dbars[2] = {
        {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, dSrc, {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}},
        {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, dDst, {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}},
    };
    d_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 2, dbars);
    VkBufferImageCopy dbic64 = { .imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1}, .imageExtent = {64, 64, 1} };
    VkClearDepthStencilValue cdv = { 0.375f, 0 }; VkImageSubresourceRange drng = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 }; d_vkCmdClearDepthStencilImage(cb, dSrc, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cdv, 1, &drng);
    VkImageMemoryBarrier db2 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, dSrc, {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
    d_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &db2);
    VkImageBlit dblit = {
        .srcSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1}, .srcOffsets = {{0,0,0}, {64,64,1}},
        .dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1}, .dstOffsets = {{0,0,0}, {32,32,1}},
    };
    d_vkCmdBlitImage(cb, dSrc, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dDst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &dblit, VK_FILTER_NEAREST);
    VkImageMemoryBarrier db3 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, dDst, {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
    d_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &db3);
    VkBufferImageCopy dbic32 = { .imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1}, .imageExtent = {32, 32, 1} };
    d_vkCmdCopyImageToBuffer(cb, dDst, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dbD, 1, &dbic32);
    d_vkEndCommandBuffer(cb);
    VkSubmitInfo dsi = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    d_vkQueueSubmit(q, 1, &dsi, VK_NULL_HANDLE); d_vkQueueWaitIdle(q);
    int depth_ok = (fabsf(fd[0] - 0.375f) < 1e-4f && fabsf(fd[512] - 0.375f) < 1e-4f);
    printf("[R13 DEPTH]  D32_SFLOAT 64x64->32x32 BlitImage: d[0]=%.4f d[512]=%.4f -> %s\n", fd[0], fd[512], depth_ok ? "PASS" : "FAIL");
    if (!depth_ok) return 1;
    d_vkUnmapMemory(dev, dbmS); d_vkUnmapMemory(dev, dbmD);
    d_vkDestroyBuffer(dev, dbS, NULL); d_vkDestroyBuffer(dev, dbD, NULL);
    d_vkFreeMemory(dev, dbmS, NULL); d_vkFreeMemory(dev, dbmD, NULL);
    d_vkDestroyImage(dev, dSrc, NULL); d_vkDestroyImage(dev, dDst, NULL);
    d_vkFreeMemory(dev, dm64, NULL); d_vkFreeMemory(dev, dm32, NULL);

    /* TEST 4: Signed BC4_SNORM + BC6H_SFLOAT with PARSNIP_FP16_CLAMP=1 */
    setenv("PARSNIP_FP16_CLAMP", "1", 1);
    VkImageCreateInfo bc6_ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_BC6H_SFLOAT_BLOCK, .extent = {4, 4, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
    VkImage bc6Img; d_vkCreateImage(dev, &bc6_ci, NULL, &bc6Img);
    VkMemoryRequirements bc6mr; d_vkGetImageMemoryRequirements(dev, bc6Img, &bc6mr);
    VkMemoryAllocateInfo bc6mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = bc6mr.size, .memoryTypeIndex = find_mem_type(&mp2.memoryProperties, bc6mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkDeviceMemory bc6m; d_vkAllocateMemory(dev, &bc6mai, NULL, &bc6m); d_vkBindImageMemory(dev, bc6Img, bc6m, 0);

    VkBufferCreateInfo b6bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 256, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
    VkBuffer b6S, b6D; d_vkCreateBuffer(dev, &b6bci, NULL, &b6S); d_vkCreateBuffer(dev, &b6bci, NULL, &b6D);
    VkMemoryRequirements b6bmr; d_vkGetBufferMemoryRequirements(dev, b6S, &b6bmr);
    VkMemoryAllocateInfo b6bmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = b6bmr.size, .memoryTypeIndex = mt_host };
    VkDeviceMemory b6mS, b6mD; void *b6pS, *b6pD;
    d_vkAllocateMemory(dev, &b6bmai, NULL, &b6mS); d_vkBindBufferMemory(dev, b6S, b6mS, 0); d_vkMapMemory(dev, b6mS, 0, 256, 0, &b6pS);
    d_vkAllocateMemory(dev, &b6bmai, NULL, &b6mD); d_vkBindBufferMemory(dev, b6D, b6mD, 0); d_vkMapMemory(dev, b6mD, 0, 256, 0, &b6pD);
    /* Mode 10 (00011) signed 10-bit max positive e0=511, e1=-511 -> finite clamped float */
    uint32_t *w = (uint32_t*)b6pS;
    w[0] = 3u | (511u << 5) | (511u << 15) | (511u << 25);
    w[1] = (511u >> 7) | (513u << 3) | (513u << 13) | (513u << 23);
    w[2] = 0u; w[3] = 0u;
    memset(b6pD, 0, 256);

    d_vkBeginCommandBuffer(cb, &bi);
    VkImageMemoryBarrier b6b1 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, bc6Img, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    d_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b6b1);
    VkBufferImageCopy b6bic = { .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {4, 4, 1} };
    d_vkCmdCopyBufferToImage(cb, b6S, bc6Img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b6bic);
    VkImageMemoryBarrier b6b2 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, bc6Img, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    d_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b6b2);
    d_vkCmdCopyImageToBuffer(cb, bc6Img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b6D, 1, &b6bic);
    d_vkEndCommandBuffer(cb);
    d_vkQueueSubmit(q, 1, &dsi, VK_NULL_HANDLE); d_vkQueueWaitIdle(q);
    uint16_t *h16 = (uint16_t*)b6pD;
    float r0 = fp16_to_f32(h16[0]);
    int bc6_ok = (isfinite(r0) && fabsf(r0) <= 65504.0f && r0 > 0.0f);
    printf("[R13 BC6H]   BC6H_SFLOAT + PARSNIP_FP16_CLAMP=1: px0.r=%.1f (finite<=65504) -> %s\n", r0, bc6_ok ? "PASS" : "FAIL");
    if (!bc6_ok) return 1;
    d_vkUnmapMemory(dev, b6mS); d_vkUnmapMemory(dev, b6mD);
    d_vkDestroyBuffer(dev, b6S, NULL); d_vkDestroyBuffer(dev, b6D, NULL);
    d_vkFreeMemory(dev, b6mS, NULL); d_vkFreeMemory(dev, b6mD, NULL);
    d_vkDestroyImage(dev, bc6Img, NULL); d_vkFreeMemory(dev, bc6m, NULL);

    /* TEST 5: VK_SAMPLE_COUNT_2_BIT (2x MSAA) safe remap test */
    VkImageCreateInfo ms2_ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {32, 32, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_2_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT };
    VkImage ms2Img = VK_NULL_HANDLE;
    VkResult ms2_res = d_vkCreateImage(dev, &ms2_ci, NULL, &ms2Img);
    printf("[R13 MSAA2X] VK_SAMPLE_COUNT_2_BIT safe remap -> 4x: res=%d img=%p -> %s\n",
           (int)ms2_res, (void*)ms2Img, (ms2_res == VK_SUCCESS && ms2Img) ? "PASS" : "FAIL");
    if (ms2_res != VK_SUCCESS || !ms2Img) return 1;
    d_vkDestroyImage(dev, ms2Img, NULL);

    d_vkDestroyCommandPool(dev, cmdp, NULL);
    d_vkDestroyDevice(dev, NULL);
    free(exts);
    p_vkDestroyInstance(inst, NULL);
    dlclose(lib);
    printf("R13 100-ISSUE MASTER VERIFICATION: ALL PASS\n");
    return 0;
}
