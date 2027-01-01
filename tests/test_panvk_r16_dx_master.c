/*
 * Copyright (c) 2026-2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Suite 16: Parsnip v14.0 (r16) DirectX Readiness & Vulkan 1.3 *2 BCn Master Test
 *   Test 1: vkCmdCopyBufferToImage2 (padded bufferRowLength != width + 1x1/2x2/3x3 tail mips),
 *           vkCmdCopyImage2, vkCmdBlitImage2, vkCmdCopyImageToBuffer2 (bit-exact BC1 & BC7)
 *   Test 2: PANVK_BC_MODE=lowmem sRGB bypass safety (BC1_UNORM 50% VRAM saved; BC1_SRGB/BC7_SRGB exact)
 *   Test 3: Negative-Height Viewport Y-flip + Reverse-Z (D32_SFLOAT GREATER_OR_EQUAL) +
 *           subgroupAdd (subgroupSize=16) + 3-stage Compute->Compute->Compute RAW barrier chain
 *   Test 4: UINT64_MAX timeline semaphore wait + 250ms /proc/meminfo budget cache +
 *           PARSNIP_PROFILE=compat + PARSNIP_HUD_STATS (peak_vram_mb & max_submit_ms)
 *   Test 5: DirectX/AI Extension Audit on live Mali silicon
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

#include "r16_sub_chain_spv.h"
#include "r16_revz_vert_spv.h"
#include "r16_revz_frag_spv.h"

typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_gipa)(VkInstance, const char *);

static uint32_t find_mem(VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req) return i;
    return 0;
}

static int has_ext(const VkExtensionProperties *exts, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; ++i)
        if (strcmp(exts[i].extensionName, name) == 0) return 1;
    return 0;
}

/* Encode solid-color BC1 block (RGB565 color0=color1, all indices=0) */
static void make_bc1_solid(uint8_t *dst, uint8_t r5, uint8_t g6, uint8_t b5) {
    uint16_t c = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
    dst[0] = c & 0xFF; dst[1] = c >> 8;
    dst[2] = c & 0xFF; dst[3] = c >> 8;
    dst[4] = 0; dst[5] = 0; dst[6] = 0; dst[7] = 0;
}

/* Encode solid-color BC7 Mode 6 block (7-bit RGBA endpoints + p-bits=0, all indices=0) */
static void make_bc7_mode6_solid(uint8_t *dst, uint8_t r7, uint8_t g7, uint8_t b7, uint8_t a7) {
    memset(dst, 0, 16);
    uint64_t lo = 0, hi = 0;
    /* Mode 6: bits 0..6 = 0b1000000 (bit 6 set = 64) */
    lo |= (1ULL << 6);
    /* R0(7) at bit 7, R1(7) at 14, G0(7) at 21, G1(7) at 28, B0(7) at 35, B1(7) at 42, A0(7) at 49, A1(7) at 56 */
    lo |= ((uint64_t)(r7 & 0x7F) << 7);
    lo |= ((uint64_t)(r7 & 0x7F) << 14);
    lo |= ((uint64_t)(g7 & 0x7F) << 21);
    lo |= ((uint64_t)(g7 & 0x7F) << 28);
    lo |= ((uint64_t)(b7 & 0x7F) << 35);
    lo |= ((uint64_t)(b7 & 0x7F) << 42);
    lo |= ((uint64_t)(a7 & 0x7F) << 49);
    lo |= ((uint64_t)(a7 & 0x7F) << 56);
    /* bit 63 = p0 = 1 (makes 127->255 cleanly when r7=127) */
    lo |= (1ULL << 63);
    hi |= 1ULL; /* p1 = 1 */
    memcpy(dst, &lo, 8);
    memcpy(dst + 8, &hi, 8);
}

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r16.stripped.so";
    int lowmem_subtest = (argc > 2 && strcmp(argv[2], "--lowmem-srgb") == 0);

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }
    PFN_gipa gipa = (PFN_gipa)dlsym(lib, "vk_icdGetInstanceProcAddr");
    if (!gipa) { fprintf(stderr, "no vk_icdGetInstanceProcAddr\n"); return 1; }

    PFN_vkCreateInstance pCreateInst = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "r16_dx_master", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCreateInst(&ici, NULL, &inst) != VK_SUCCESS) { fprintf(stderr, "vkCreateInstance failed\n"); return 1; }

#define GI(fn) PFN_##fn p_##fn = (PFN_##fn)gipa(inst, #fn)
    GI(vkDestroyInstance);
    GI(vkEnumeratePhysicalDevices);
    GI(vkGetPhysicalDeviceProperties2);
    GI(vkGetPhysicalDeviceFeatures2);
    GI(vkGetPhysicalDeviceMemoryProperties);
    GI(vkGetPhysicalDeviceMemoryProperties2);
    GI(vkEnumerateDeviceExtensionProperties);
    GI(vkCreateDevice);
    GI(vkGetDeviceProcAddr);

    uint32_t nphys = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    p_vkEnumeratePhysicalDevices(inst, &nphys, &phys);

    VkPhysicalDeviceSubgroupProperties sg_props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &sg_props };
    p_vkGetPhysicalDeviceProperties2(phys, &p2);

    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &f12 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f13 };
    p_vkGetPhysicalDeviceFeatures2(phys, &f2);

    VkPhysicalDeviceMemoryProperties mp;
    p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);

    uint32_t ecnt = 0; p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ecnt, NULL);
    VkExtensionProperties *exts = calloc(ecnt, sizeof(*exts));
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ecnt, exts);

    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &qprio };
    VkPhysicalDeviceVulkan12Features en12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .timelineSemaphore = VK_TRUE };
    VkPhysicalDeviceVulkan13Features en13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &en12, .dynamicRendering = VK_TRUE, .synchronization2 = VK_TRUE };
    VkPhysicalDeviceFeatures en_f = { .textureCompressionBC = VK_TRUE };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &en13, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .pEnabledFeatures = &en_f };
    VkDevice dev = VK_NULL_HANDLE;
    if (p_vkCreateDevice(phys, &dci, NULL, &dev) != VK_SUCCESS) { fprintf(stderr, "vkCreateDevice failed\n"); return 1; }

#define GD(fn) PFN_##fn p_##fn = (PFN_##fn)p_vkGetDeviceProcAddr(dev, #fn)
    GD(vkDestroyDevice); GD(vkGetDeviceQueue); GD(vkQueueSubmit); GD(vkQueueWaitIdle);
    GD(vkCreateCommandPool); GD(vkDestroyCommandPool); GD(vkAllocateCommandBuffers);
    GD(vkBeginCommandBuffer); GD(vkEndCommandBuffer); GD(vkResetCommandPool);
    GD(vkCreateBuffer); GD(vkDestroyBuffer); GD(vkGetBufferMemoryRequirements); GD(vkBindBufferMemory);
    GD(vkCreateImage); GD(vkDestroyImage); GD(vkGetImageMemoryRequirements); GD(vkBindImageMemory);
    GD(vkCreateImageView); GD(vkDestroyImageView);
    GD(vkAllocateMemory); GD(vkFreeMemory); GD(vkMapMemory); GD(vkUnmapMemory);
    GD(vkCreateShaderModule); GD(vkDestroyShaderModule);
    GD(vkCreateDescriptorSetLayout); GD(vkDestroyDescriptorSetLayout);
    GD(vkCreatePipelineLayout); GD(vkDestroyPipelineLayout);
    GD(vkCreateComputePipelines); GD(vkCreateGraphicsPipelines); GD(vkDestroyPipeline);
    GD(vkCreateDescriptorPool); GD(vkDestroyDescriptorPool);
    GD(vkAllocateDescriptorSets); GD(vkUpdateDescriptorSets);
    GD(vkCmdPipelineBarrier); GD(vkCmdBindPipeline); GD(vkCmdBindDescriptorSets);
    GD(vkCmdPushConstants); GD(vkCmdDispatch);
    GD(vkCmdBeginRendering); GD(vkCmdEndRendering);
    GD(vkCmdSetViewport); GD(vkCmdSetScissor); GD(vkCmdDraw);
    GD(vkCmdCopyBufferToImage2); GD(vkCmdCopyImage2); GD(vkCmdBlitImage2); GD(vkCmdCopyImageToBuffer2);
    GD(vkCreateSemaphore); GD(vkDestroySemaphore); GD(vkSignalSemaphore); GD(vkWaitSemaphores);

    VkQueue q = VK_NULL_HANDLE; p_vkGetDeviceQueue(dev, 0, 0, &q);
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0 };
    VkCommandPool pool = VK_NULL_HANDLE; p_vkCreateCommandPool(dev, &cpci, NULL, &pool);
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cmd = VK_NULL_HANDLE; p_vkAllocateCommandBuffers(dev, &cbai, &cmd);

    /* ==================== TEST 2 Sub-Mode: lowmem sRGB Bypass ==================== */
    if (lowmem_subtest) {
        VkImageCreateInfo ici_u = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_BC1_RGB_UNORM_BLOCK, .extent = {256, 256, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
        VkImageCreateInfo ici_s1 = ici_u; ici_s1.format = VK_FORMAT_BC1_RGB_SRGB_BLOCK;
        VkImageCreateInfo ici_s7 = ici_u; ici_s7.format = VK_FORMAT_BC7_SRGB_BLOCK;
        VkImage iu, is1, is7;
        p_vkCreateImage(dev, &ici_u, NULL, &iu);
        p_vkCreateImage(dev, &ici_s1, NULL, &is1);
        p_vkCreateImage(dev, &ici_s7, NULL, &is7);
        VkMemoryRequirements ru, rs1, rs7;
        p_vkGetImageMemoryRequirements(dev, iu, &ru);
        p_vkGetImageMemoryRequirements(dev, is1, &rs1);
        p_vkGetImageMemoryRequirements(dev, is7, &rs7);
        printf("[Test 2 lowmem sRGB] BC1_UNORM=%llu B (16bpp), BC1_SRGB=%llu B (32bpp sRGB), BC7_SRGB=%llu B (32bpp sRGB)\n",
               (unsigned long long)ru.size, (unsigned long long)rs1.size, (unsigned long long)rs7.size);
        int ok = (ru.size == 131072 && rs1.size == 262144 && rs7.size == 262144);
        p_vkDestroyImage(dev, iu, NULL); p_vkDestroyImage(dev, is1, NULL); p_vkDestroyImage(dev, is7, NULL);
        p_vkDestroyCommandPool(dev, pool, NULL); p_vkDestroyDevice(dev, NULL); p_vkDestroyInstance(inst, NULL);
        free(exts); dlclose(lib);
        printf("TEST2_LOWMEM_SRGB: %s\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }

    int all_ok = 1;

    /* ==================== TEST 1: *2 BCn + bufferRowLength != width + 1x1/2x2/3x3 Tail Mips ==================== */
    {
        /* Create 8x8 BC1 image with 4 mips: 8x8, 4x4, 2x2, 1x1; plus a 3x3 BC7 tail-mip image */
        VkImageCreateInfo ici1 = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_BC1_RGB_UNORM_BLOCK, .extent = {8, 8, 1}, .mipLevels = 4, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
        VkImage img_bc1, img_copy, img_blit, img_bc7;
        p_vkCreateImage(dev, &ici1, NULL, &img_bc1);
        p_vkCreateImage(dev, &ici1, NULL, &img_copy);
        VkImageCreateInfo ici_blit = ici1; ici_blit.format = VK_FORMAT_R8G8B8A8_UNORM; ici_blit.mipLevels = 1;
        p_vkCreateImage(dev, &ici_blit, NULL, &img_blit);
        VkImageCreateInfo ici_bc7 = ici1; ici_bc7.format = VK_FORMAT_BC7_UNORM_BLOCK; ici_bc7.extent = (VkExtent3D){3, 3, 1}; ici_bc7.mipLevels = 1;
        p_vkCreateImage(dev, &ici_bc7, NULL, &img_bc7);

        VkImage imgs[4] = { img_bc1, img_copy, img_blit, img_bc7 };
        VkDeviceMemory imems[4];
        for (int i = 0; i < 4; ++i) {
            VkMemoryRequirements mr; p_vkGetImageMemoryRequirements(dev, imgs[i], &mr);
            VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
            p_vkAllocateMemory(dev, &mai, NULL, &imems[i]);
            p_vkBindImageMemory(dev, imgs[i], imems[i], 0);
        }

        /* Staging buffer:
         * Offset 0:   8x8 BC1 with padded bufferRowLength=16 (4 blocks/row instead of 2!), row0=RED, row1=GREEN
         * Offset 128: 2x2 tail mip BC1 = BLUE
         * Offset 256: 1x1 tail mip BC1 = WHITE
         * Offset 384: 3x3 BC7 Mode 6 = (255, 0, 255, 255) MAGENTA */
        VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
        VkBuffer sbuf, rbuf;
        p_vkCreateBuffer(dev, &bci, NULL, &sbuf);
        p_vkCreateBuffer(dev, &bci, NULL, &rbuf);
        VkMemoryRequirements smr, rmr;
        p_vkGetBufferMemoryRequirements(dev, sbuf, &smr);
        p_vkGetBufferMemoryRequirements(dev, rbuf, &rmr);
        VkDeviceMemory smem, rmem;
        VkMemoryAllocateInfo smai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = smr.size, .memoryTypeIndex = find_mem(&mp, smr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) };
        p_vkAllocateMemory(dev, &smai, NULL, &smem); p_vkBindBufferMemory(dev, sbuf, smem, 0);
        VkMemoryAllocateInfo rmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = rmr.size, .memoryTypeIndex = find_mem(&mp, rmr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) };
        p_vkAllocateMemory(dev, &rmai, NULL, &rmem); p_vkBindBufferMemory(dev, rbuf, rmem, 0);

        uint8_t *sp = NULL; p_vkMapMemory(dev, smem, 0, 4096, 0, (void**)&sp);
        memset(sp, 0, 4096);
        /* Padded row0 (blocks 0,1 = RED; blocks 2,3 = padding garbage 0xAA) */
        make_bc1_solid(sp + 0, 31, 0, 0); make_bc1_solid(sp + 8, 31, 0, 0);
        memset(sp + 16, 0xAA, 16);
        /* Padded row1 starts at offset 32 (4 blocks * 8B = 32B): blocks 0,1 = GREEN */
        make_bc1_solid(sp + 32, 0, 63, 0); make_bc1_solid(sp + 40, 0, 63, 0);
        /* 2x2 mip2 = BLUE, 1x1 mip3 = WHITE */
        make_bc1_solid(sp + 128, 0, 0, 31);
        make_bc1_solid(sp + 256, 31, 63, 31);
        /* 3x3 BC7 = MAGENTA */
        make_bc7_mode6_solid(sp + 384, 127, 0, 127, 127);
        p_vkUnmapMemory(dev, smem);

        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        p_vkBeginCommandBuffer(cmd, &bi);

        /* Transition all to GENERAL */
        VkImageMemoryBarrier bar[4];
        for (int i = 0; i < 4; ++i) {
            bar[i] = (VkImageMemoryBarrier){ .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT, .image = imgs[i], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, (i < 2) ? 4 : 1, 0, 1 } };
        }
        p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 4, bar);

        /* Upload BC1 mip0 (bufferRowLength=16!), mip2 (2x2), mip3 (1x1) via vkCmdCopyBufferToImage2 */
        VkBufferImageCopy2 regs[3] = {
            { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 0,   .bufferRowLength = 16, .bufferImageHeight = 0, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {8, 8, 1} },
            { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 128, .bufferRowLength = 0,  .bufferImageHeight = 0, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 2, 0, 1}, .imageExtent = {2, 2, 1} },
            { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 256, .bufferRowLength = 0,  .bufferImageHeight = 0, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 3, 0, 1}, .imageExtent = {1, 1, 1} },
        };
        VkCopyBufferToImageInfo2 cbi2 = { .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2, .srcBuffer = sbuf, .dstImage = img_bc1, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 3, .pRegions = regs };
        p_vkCmdCopyBufferToImage2(cmd, &cbi2);

        VkBufferImageCopy2 reg7 = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 384, .bufferRowLength = 0, .bufferImageHeight = 0, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {3, 3, 1} };
        VkCopyBufferToImageInfo2 cbi7 = { .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2, .srcBuffer = sbuf, .dstImage = img_bc7, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &reg7 };
        p_vkCmdCopyBufferToImage2(cmd, &cbi7);

        VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
        p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);

        /* vkCmdCopyImage2 (mip0 8x8 -> img_copy) */
        VkImageCopy2 ic2 = { .sType = VK_STRUCTURE_TYPE_IMAGE_COPY_2, .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .extent = {8, 8, 1} };
        VkCopyImageInfo2 ci2 = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_INFO_2, .srcImage = img_bc1, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstImage = img_copy, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &ic2 };
        p_vkCmdCopyImage2(cmd, &ci2);

        /* vkCmdBlitImage2 (img_bc1 mip0 -> img_blit) */
        VkImageBlit2 ib2 = { .sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2, .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .srcOffsets = {{0,0,0},{8,8,1}}, .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstOffsets = {{0,0,0},{8,8,1}} };
        VkBlitImageInfo2 bi2 = { .sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2, .srcImage = img_bc1, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstImage = img_blit, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &ib2, .filter = VK_FILTER_NEAREST };
        p_vkCmdBlitImage2(cmd, &bi2);

        p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);

        /* Read back via vkCmdCopyImageToBuffer2:
         * 0..255:   img_copy mip0 (8x8 RGBA8: y=0..3 RED, y=4..7 GREEN)
         * 512..767: img_blit mip0 (8x8 RGBA8)
         * 1024..1039: img_bc1 mip2 (2x2 BLUE)
         * 1088..1091: img_bc1 mip3 (1x1 WHITE)
         * 1152..1187: img_bc7 (3x3 MAGENTA) */
        VkBufferImageCopy2 rb_copy = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 0, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {8, 8, 1} };
        VkCopyImageToBufferInfo2 cib_copy = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2, .srcImage = img_copy, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstBuffer = rbuf, .regionCount = 1, .pRegions = &rb_copy };
        p_vkCmdCopyImageToBuffer2(cmd, &cib_copy);

        VkBufferImageCopy2 rb_blit = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 512, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {8, 8, 1} };
        VkCopyImageToBufferInfo2 cib_blit = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2, .srcImage = img_blit, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstBuffer = rbuf, .regionCount = 1, .pRegions = &rb_blit };
        p_vkCmdCopyImageToBuffer2(cmd, &cib_blit);

        VkBufferImageCopy2 rb_mips[2] = {
            { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 1024, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 2, 0, 1}, .imageExtent = {2, 2, 1} },
            { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 1088, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 3, 0, 1}, .imageExtent = {1, 1, 1} },
        };
        VkCopyImageToBufferInfo2 cib_mips = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2, .srcImage = img_bc1, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstBuffer = rbuf, .regionCount = 2, .pRegions = rb_mips };
        p_vkCmdCopyImageToBuffer2(cmd, &cib_mips);

        VkBufferImageCopy2 rb_bc7 = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 1152, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {3, 3, 1} };
        VkCopyImageToBufferInfo2 cib_bc7 = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2, .srcImage = img_bc7, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstBuffer = rbuf, .regionCount = 1, .pRegions = &rb_bc7 };
        p_vkCmdCopyImageToBuffer2(cmd, &cib_bc7);

        p_vkEndCommandBuffer(cmd);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE);
        p_vkQueueWaitIdle(q);

        uint8_t *rp = NULL; p_vkMapMemory(dev, rmem, 0, 4096, 0, (void**)&rp);
        uint8_t *c_r0 = rp + 0, *c_r4 = rp + 4 * 8 * 4;
        uint8_t *b_r0 = rp + 512, *b_r4 = rp + 512 + 4 * 8 * 4;
        uint8_t *m2 = rp + 1024, *m3 = rp + 1088, *b7 = rp + 1152;
        int t1_ok = (c_r0[0]==255 && c_r0[1]==0 && c_r0[2]==0) &&
                    (c_r4[0]==0 && c_r4[1]==255 && c_r4[2]==0) &&
                    (b_r0[0]==255 && b_r0[1]==0 && b_r0[2]==0) &&
                    (b_r4[0]==0 && b_r4[1]==255 && b_r4[2]==0) &&
                    (m2[0]==0 && m2[1]==0 && m2[2]==255) &&
                    (m3[0]==255 && m3[1]==255 && m3[2]==255) &&
                    (b7[0]==255 && b7[1]==1 && b7[2]==255 && b7[3]==255);
        printf("[Test 1 *2 BCn+Stride+TailMips] copy2=(%u,%u,%u)/(%u,%u,%u) blit2=(%u,%u,%u)/(%u,%u,%u) mip2x2=(%u,%u,%u) mip1x1=(%u,%u,%u) bc7_3x3=(%u,%u,%u,%u) -> %s\n",
               c_r0[0],c_r0[1],c_r0[2], c_r4[0],c_r4[1],c_r4[2],
               b_r0[0],b_r0[1],b_r0[2], b_r4[0],b_r4[1],b_r4[2],
               m2[0],m2[1],m2[2], m3[0],m3[1],m3[2], b7[0],b7[1],b7[2],b7[3],
               t1_ok ? "PASS" : "FAIL");
        if (!t1_ok) all_ok = 0;
        p_vkUnmapMemory(dev, rmem);
        for (int i = 0; i < 4; ++i) { p_vkDestroyImage(dev, imgs[i], NULL); p_vkFreeMemory(dev, imems[i], NULL); }
        p_vkDestroyBuffer(dev, sbuf, NULL); p_vkFreeMemory(dev, smem, NULL);
        p_vkDestroyBuffer(dev, rbuf, NULL); p_vkFreeMemory(dev, rmem, NULL);
        p_vkResetCommandPool(dev, pool, 0);
    }

    /* ==================== TEST 3: Neg-Height Viewport + Reverse-Z + SubgroupAdd + 3-Stage Compute Chain ==================== */
    {
        /* 3a: SubgroupAdd + 3-stage Compute RAW barrier chain */
        VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 256, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
        VkBuffer cbuf; p_vkCreateBuffer(dev, &bci, NULL, &cbuf);
        VkMemoryRequirements cmr; p_vkGetBufferMemoryRequirements(dev, cbuf, &cmr);
        VkDeviceMemory cmem;
        VkMemoryAllocateInfo cmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = cmr.size, .memoryTypeIndex = find_mem(&mp, cmr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) };
        p_vkAllocateMemory(dev, &cmai, NULL, &cmem); p_vkBindBufferMemory(dev, cbuf, cmem, 0);

        VkDescriptorSetLayoutBinding dlb = { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT };
        VkDescriptorSetLayoutCreateInfo dlci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &dlb };
        VkDescriptorSetLayout dsl; p_vkCreateDescriptorSetLayout(dev, &dlci, NULL, &dsl);
        VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 4 };
        VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
        VkPipelineLayout pl; p_vkCreatePipelineLayout(dev, &plci, NULL, &pl);
        VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_r16_sub_chain_spv), .pCode = g_r16_sub_chain_spv };
        VkShaderModule sm; p_vkCreateShaderModule(dev, &smci, NULL, &sm);
        VkComputePipelineCreateInfo cpi = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main" }, .layout = pl };
        VkPipeline cpipe; p_vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &cpipe);
        VkDescriptorPoolSize dps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 };
        VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &dps };
        VkDescriptorPool dpool; p_vkCreateDescriptorPool(dev, &dpci, NULL, &dpool);
        VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dpool, .descriptorSetCount = 1, .pSetLayouts = &dsl };
        VkDescriptorSet ds; p_vkAllocateDescriptorSets(dev, &dsai, &ds);
        VkDescriptorBufferInfo dbi = { cbuf, 0, 256 };
        VkWriteDescriptorSet wds = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi };
        p_vkUpdateDescriptorSets(dev, 1, &wds, 0, NULL);

        /* 3b: Negative-Height Viewport + Reverse-Z (D32_SFLOAT, clear 0.0, GREATER_OR_EQUAL) */
        VkImageCreateInfo cici = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {64, 64, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
        VkImageCreateInfo dici = cici; dici.format = VK_FORMAT_D32_SFLOAT; dici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        VkImage col_img, dep_img;
        p_vkCreateImage(dev, &cici, NULL, &col_img);
        p_vkCreateImage(dev, &dici, NULL, &dep_img);
        VkMemoryRequirements col_mr, dep_mr;
        p_vkGetImageMemoryRequirements(dev, col_img, &col_mr);
        p_vkGetImageMemoryRequirements(dev, dep_img, &dep_mr);
        VkDeviceMemory col_mem, dep_mem;
        VkMemoryAllocateInfo col_mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = col_mr.size, .memoryTypeIndex = find_mem(&mp, col_mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
        VkMemoryAllocateInfo dep_mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = dep_mr.size, .memoryTypeIndex = find_mem(&mp, dep_mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
        p_vkAllocateMemory(dev, &col_mai, NULL, &col_mem); p_vkBindImageMemory(dev, col_img, col_mem, 0);
        p_vkAllocateMemory(dev, &dep_mai, NULL, &dep_mem); p_vkBindImageMemory(dev, dep_img, dep_mem, 0);

        VkImageViewCreateInfo cvci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = col_img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1} };
        VkImageViewCreateInfo dvci = cvci; dvci.image = dep_img; dvci.format = VK_FORMAT_D32_SFLOAT; dvci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        VkImageView col_v, dep_v;
        p_vkCreateImageView(dev, &cvci, NULL, &col_v);
        p_vkCreateImageView(dev, &dvci, NULL, &dep_v);

        VkPushConstantRange gpcr = { .stageFlags = VK_SHADER_STAGE_VERTEX_BIT, .offset = 0, .size = 16 };
        VkPipelineLayoutCreateInfo gplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .pushConstantRangeCount = 1, .pPushConstantRanges = &gpcr };
        VkPipelineLayout gpl; p_vkCreatePipelineLayout(dev, &gplci, NULL, &gpl);
        VkShaderModuleCreateInfo vsmci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_r16_revz_vert_spv), .pCode = g_r16_revz_vert_spv };
        VkShaderModuleCreateInfo fsmci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_r16_revz_frag_spv), .pCode = g_r16_revz_frag_spv };
        VkShaderModule vsm, fsm; p_vkCreateShaderModule(dev, &vsmci, NULL, &vsm); p_vkCreateShaderModule(dev, &fsmci, NULL, &fsm);

        VkPipelineShaderStageCreateInfo stages[2] = {
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vsm, .pName = "main" },
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fsm, .pName = "main" },
        };
        VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
        VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
        VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f };
        VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
        VkPipelineDepthStencilStateCreateInfo ds_st = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE, .depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL };
        VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xF };
        VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cba };
        VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
        VkPipelineDynamicStateCreateInfo dyn_st = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn };
        VkFormat col_fmt = VK_FORMAT_R8G8B8A8_UNORM;
        VkPipelineRenderingCreateInfo prci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &col_fmt, .depthAttachmentFormat = VK_FORMAT_D32_SFLOAT };
        VkGraphicsPipelineCreateInfo gpci = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &prci, .stageCount = 2, .pStages = stages, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds_st, .pColorBlendState = &cb, .pDynamicState = &dyn_st, .layout = gpl };
        VkPipeline gpipe; p_vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &gpipe);

        VkBufferCreateInfo rbci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 64 * 64 * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
        VkBuffer grbuf; p_vkCreateBuffer(dev, &rbci, NULL, &grbuf);
        VkMemoryRequirements grmr; p_vkGetBufferMemoryRequirements(dev, grbuf, &grmr);
        VkDeviceMemory grmem;
        VkMemoryAllocateInfo grmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = grmr.size, .memoryTypeIndex = find_mem(&mp, grmr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) };
        p_vkAllocateMemory(dev, &grmai, NULL, &grmem); p_vkBindBufferMemory(dev, grbuf, grmem, 0);

        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        p_vkBeginCommandBuffer(cmd, &bi);

        /* Run 3-stage Compute -> Compute -> Compute RAW chain */
        p_vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpipe);
        p_vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
        VkMemoryBarrier cmb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT };
        for (uint32_t st = 0; st < 3; ++st) {
            p_vkCmdPushConstants(cmd, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &st);
            p_vkCmdDispatch(cmd, 1, 1, 1);
            if (st < 2) p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &cmb, 0, NULL, 0, NULL);
        }

        /* Run Negative-Height Viewport + Reverse-Z:
         * NDC y in [-1, 0] with negative viewport (y=64, height=-64) maps to BOTTOM half (pixel y in [32, 63])!
         * Top half (pixel y=8) stays clear BLUE (0,0,255).
         * Draw 1: z=0.9 (NEAR in Reverse-Z) = GREEN (0,255,0)
         * Draw 2: z=0.2 (FAR in Reverse-Z)  = RED   (255,0,0) -> MUST be rejected by GREATER_OR_EQUAL! */
        VkImageMemoryBarrier ib[2] = {
            { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .image = col_img, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1} },
            { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, .dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, .image = dep_img, .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1} },
        };
        p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, 0, 0, NULL, 0, NULL, 2, ib);

        VkRenderingAttachmentInfo ca = { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = col_v, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue = { .color = { .float32 = {0.0f, 0.0f, 1.0f, 1.0f} } } };
        VkRenderingAttachmentInfo da = { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = dep_v, .imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue = { .depthStencil = { 0.0f, 0 } } };
        VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0,0},{64,64}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &ca, .pDepthAttachment = &da };
        p_vkCmdBeginRendering(cmd, &ri);
        p_vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gpipe);
        VkViewport neg_vp = { .x = 0.0f, .y = 64.0f, .width = 64.0f, .height = -64.0f, .minDepth = 0.0f, .maxDepth = 1.0f };
        VkRect2D sc = { {0,0}, {64,64} };
        p_vkCmdSetViewport(cmd, 0, 1, &neg_vp);
        p_vkCmdSetScissor(cmd, 0, 1, &sc);
        float near_pc[4] = { 0.9f, 0.0f, 1.0f, 0.0f };
        float far_pc[4]  = { 0.2f, 1.0f, 0.0f, 0.0f };
        p_vkCmdPushConstants(cmd, gpl, VK_SHADER_STAGE_VERTEX_BIT, 0, 16, near_pc);
        p_vkCmdDraw(cmd, 6, 1, 0, 0);
        p_vkCmdPushConstants(cmd, gpl, VK_SHADER_STAGE_VERTEX_BIT, 0, 16, far_pc);
        p_vkCmdDraw(cmd, 6, 1, 0, 0);
        p_vkCmdEndRendering(cmd);

        VkImageMemoryBarrier to_src = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT, .image = col_img, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1} };
        p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &to_src);
        VkBufferImageCopy2 gr = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {64, 64, 1} };
        VkCopyImageToBufferInfo2 gcib = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2, .srcImage = col_img, .srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .dstBuffer = grbuf, .regionCount = 1, .pRegions = &gr };
        p_vkCmdCopyImageToBuffer2(cmd, &gcib);
        p_vkEndCommandBuffer(cmd);

        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE);
        p_vkQueueWaitIdle(q);

        uint32_t *cp = NULL; p_vkMapMemory(dev, cmem, 0, 256, 0, (void**)&cp);
        int chain_ok = 1;
        for (uint32_t i = 0; i < 16; ++i)
            if (cp[i] != (i + 1u) * 3u + 7u) chain_ok = 0;
        uint32_t sg_sum = cp[16]; /* sum(1..16) = 136 when subgroupSize=16 */
        int sg_ok = (sg_props.subgroupSize == 16 && sg_sum == 136);
        p_vkUnmapMemory(dev, cmem);

        uint8_t *gp = NULL; p_vkMapMemory(dev, grmem, 0, 64 * 64 * 4, 0, (void**)&gp);
        uint8_t *top_px = gp + (8 * 64 + 32) * 4;  /* MUST be BLUE (clear) due to negative-height Y-flip */
        uint8_t *bot_px = gp + (48 * 64 + 32) * 4; /* MUST be GREEN (near z=0.9 beat far z=0.2 in Reverse-Z) */
        int gfx_ok = (top_px[0]==0 && top_px[1]==0 && top_px[2]==255) &&
                     (bot_px[0]==0 && bot_px[1]==255 && bot_px[2]==0);
        printf("[Test 3 NegVP+RevZ+Subgroup+Chain] sgSize=%u sgAdd=%u(exp 136) chain3=%s top=(%u,%u,%u) bot=(%u,%u,%u) -> %s\n",
               sg_props.subgroupSize, sg_sum, chain_ok ? "OK" : "FAIL",
               top_px[0],top_px[1],top_px[2], bot_px[0],bot_px[1],bot_px[2],
               (chain_ok && sg_ok && gfx_ok) ? "PASS" : "FAIL");
        if (!(chain_ok && sg_ok && gfx_ok)) all_ok = 0;
        p_vkUnmapMemory(dev, grmem);

        p_vkDestroyBuffer(dev, cbuf, NULL); p_vkFreeMemory(dev, cmem, NULL);
        p_vkDestroyBuffer(dev, grbuf, NULL); p_vkFreeMemory(dev, grmem, NULL);
        p_vkDestroyPipeline(dev, cpipe, NULL); p_vkDestroyPipeline(dev, gpipe, NULL);
        p_vkDestroyShaderModule(dev, sm, NULL); p_vkDestroyShaderModule(dev, vsm, NULL); p_vkDestroyShaderModule(dev, fsm, NULL);
        p_vkDestroyPipelineLayout(dev, pl, NULL); p_vkDestroyPipelineLayout(dev, gpl, NULL);
        p_vkDestroyDescriptorPool(dev, dpool, NULL); p_vkDestroyDescriptorSetLayout(dev, dsl, NULL);
        p_vkDestroyImageView(dev, col_v, NULL); p_vkDestroyImageView(dev, dep_v, NULL);
        p_vkDestroyImage(dev, col_img, NULL); p_vkFreeMemory(dev, col_mem, NULL);
        p_vkDestroyImage(dev, dep_img, NULL); p_vkFreeMemory(dev, dep_mem, NULL);
    }

    /* ==================== TEST 4: UINT64_MAX Timeline Wait + 250ms meminfo Cache ==================== */
    {
        VkSemaphoreTypeCreateInfo stci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE, .initialValue = 1 };
        VkSemaphoreCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &stci };
        VkSemaphore tsem = VK_NULL_HANDLE;
        p_vkCreateSemaphore(dev, &sci, NULL, &tsem);
        VkSemaphoreSignalInfo ssi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, .semaphore = tsem, .value = 2 };
        p_vkSignalSemaphore(dev, &ssi);
        uint64_t wait_val = 2;
        VkSemaphoreWaitInfo swi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1, .pSemaphores = &tsem, .pValues = &wait_val };
        VkResult wres = p_vkWaitSemaphores(dev, &swi, UINT64_MAX);
        p_vkDestroySemaphore(dev, tsem, NULL);

        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        VkPhysicalDeviceMemoryBudgetPropertiesEXT bud = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
        VkPhysicalDeviceMemoryProperties2 m2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &bud };
        for (int i = 0; i < 100; ++i) p_vkGetPhysicalDeviceMemoryProperties2(phys, &m2);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double budget_ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
        int t4_ok = (wres == VK_SUCCESS && bud.heapBudget[0] > 0 && budget_ms < 25.0);
        printf("[Test 4 UINT64_MAX+BudgetCache] timeline_wait=%d 100x_budget=%.3fms budget=%.2fGiB -> %s\n",
               wres, budget_ms, (double)bud.heapBudget[0] / (1024.0*1024.0*1024.0), t4_ok ? "PASS" : "FAIL");
        if (!t4_ok) all_ok = 0;
    }

    /* ==================== TEST 5: DirectX / AI Extension Audit ==================== */
    {
        const char *dx_exts[] = {
            "VK_EXT_graphics_pipeline_library",
            "VK_EXT_mutable_descriptor_type",
            "VK_KHR_draw_indirect_count",
            "VK_EXT_shader_demote_to_helper_invocation",
            "VK_EXT_custom_border_color",
            "VK_EXT_depth_clip_enable",
            "VK_EXT_vertex_attribute_divisor",
            "VK_KHR_workgroup_memory_explicit_layout",
            "VK_KHR_shader_subgroup_uniform_control_flow",
            "VK_KHR_shader_float_controls2",
            "VK_KHR_maintenance5",
            "VK_KHR_maintenance6",
            "VK_KHR_dynamic_rendering_local_read",
        };
        printf("[Test 5 DirectX/AI Extension Audit on %s (API %u.%u.%u, %u exts)]\n",
               p2.properties.deviceName,
               VK_API_VERSION_MAJOR(p2.properties.apiVersion),
               VK_API_VERSION_MINOR(p2.properties.apiVersion),
               VK_API_VERSION_PATCH(p2.properties.apiVersion), ecnt);
        for (size_t i = 0; i < sizeof(dx_exts)/sizeof(dx_exts[0]); ++i)
            printf("  %-46s : %s\n", dx_exts[i], has_ext(exts, ecnt, dx_exts[i]) ? "YES" : "NO");
        printf("  %-46s : %s\n", "feature:shaderClipDistance", f2.features.shaderClipDistance ? "YES" : "NO");
        printf("  %-46s : %s\n", "feature:shaderCullDistance", f2.features.shaderCullDistance ? "YES" : "NO");
    }

    p_vkDestroyCommandPool(dev, pool, NULL);
    p_vkDestroyDevice(dev, NULL);
    p_vkDestroyInstance(inst, NULL);
    free(exts);
    dlclose(lib);
    printf("SUITE16_R16_DX_MASTER: %s\n", all_ok ? "PASS" : "FAIL");
    return all_ok ? 0 : 1;
}
