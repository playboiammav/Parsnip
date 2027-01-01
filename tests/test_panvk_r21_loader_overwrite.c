/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Suite 22 (v15.0.1-r21): Vulkan Loader Dispatch-Table Overwrite Simulation
 *   Explicitly overwrites *(void**)inst, *(void**)phys, *(void**)dev, and
 *   *(void**)cmd with a fake loader dispatch pointer (mimicking Android's
 *   libvulkan.so / Exagear / Wine / Adrenotools) and verifies:
 *     1. vkGetPhysicalDeviceProperties recognizes Mali GPU name
 *     2. vkEnumerateDeviceExtensionProperties returns full extension list (>100)
 *     3. vkCreateDevice succeeds with textureCompressionBC=VK_TRUE
 *     4. vkCmdCopyBufferToImage (BC1) decodes bit-exact pixels under overwritten cmd
 *     5. Windows cmdline ("E:\Exagear\Far Cry 3\bin\farcry3_d3d11.exe") triggers
 *        pc_dxvk auto-profile cleanly without crash or bad cache path.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_gipa)(VkInstance, const char *);

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req)
            return i;
    return 0;
}

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r21.stripped.so";

    unsetenv("PARSNIP_HEAP_PERCENT");
    setenv("PARSNIP_AUTO_PROFILE", "1", 1);
    setenv("PARSNIP_MOCK_CMDLINE", "E:\\Exagear\\Far Cry 3\\bin\\farcry3_d3d11.exe", 1);
    setenv("PARSNIP_MOCK_RAM_MB", "8192", 1);
    setenv("PARSNIP_ENV_FILE", "/nonexistent_parsnip_env_r21.txt", 1);

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }
    PFN_gipa gipa = (PFN_gipa)dlsym(lib, "vk_icdGetInstanceProcAddr");
    if (!gipa) { fprintf(stderr, "missing vk_icdGetInstanceProcAddr\n"); return 1; }

    PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");
    const char *hp = getenv("PARSNIP_HEAP_PERCENT");
    if (!hp || strcmp(hp, "0.75") != 0) {
        fprintf(stderr, "FAIL: Exagear/.exe auto-profile did not set PARSNIP_HEAP_PERCENT=0.75 (got %s)\n", hp ? hp : "NULL");
        return 1;
    }

    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "farcry3_d3d11.exe", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCI(&ici, NULL, &inst) != VK_SUCCESS || !inst) { fprintf(stderr, "vkCreateInstance failed\n"); return 1; }

    /* Simulate Vulkan loader overwriting *(void**)inst with its own dispatch table! */
    static uint64_t fake_loader_table[4] = { 0xDEADBEEFCAFEBABEULL, 0, 0, 0 };
    *(void **)inst = (void *)fake_loader_table;

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties pProps = (PFN_vkGetPhysicalDeviceProperties)gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkEnumerateDeviceExtensionProperties pExts = (PFN_vkEnumerateDeviceExtensionProperties)gipa(inst, "vkEnumerateDeviceExtensionProperties");
    PFN_vkGetPhysicalDeviceMemoryProperties pMemProps = (PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkCreateDevice pCD = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkGetDeviceProcAddr pGDPA = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkDestroyInstance pDI = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");

    uint32_t np = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    if (pEnum(inst, &np, &phys) != VK_SUCCESS || np < 1 || !phys) { fprintf(stderr, "no phys dev\n"); return 1; }

    /* Simulate Vulkan loader overwriting *(void**)phys! */
    *(void **)phys = (void *)&fake_loader_table[1];

    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof(props));
    pProps(phys, &props);
    if (!strstr(props.deviceName, "Mali")) {
        fprintf(stderr, "FAIL: GPU not recognized after loader overwrite: '%s'\n", props.deviceName);
        return 1;
    }

    uint32_t ext_cnt = 0;
    if (pExts(phys, NULL, &ext_cnt, NULL) != VK_SUCCESS || ext_cnt < 100) {
        fprintf(stderr, "FAIL: vkEnumerateDeviceExtensionProperties failed after loader overwrite (cnt=%u)\n", ext_cnt);
        return 1;
    }

    VkPhysicalDeviceMemoryProperties mp; pMemProps(phys, &mp);
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio };
    VkPhysicalDeviceFeatures feats = { .textureCompressionBC = VK_TRUE };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .pEnabledFeatures = &feats };
    VkDevice dev = VK_NULL_HANDLE;
    if (pCD(phys, &dci, NULL, &dev) != VK_SUCCESS || !dev) {
        fprintf(stderr, "FAIL: vkCreateDevice failed after loader overwrite\n");
        return 1;
    }

    /* Simulate Vulkan loader overwriting *(void**)dev! */
    *(void **)dev = (void *)&fake_loader_table[2];

    PFN_vkGetDeviceQueue pGQ = (PFN_vkGetDeviceQueue)pGDPA(dev, "vkGetDeviceQueue");
    PFN_vkAllocateMemory pAM = (PFN_vkAllocateMemory)pGDPA(dev, "vkAllocateMemory");
    PFN_vkFreeMemory pFM = (PFN_vkFreeMemory)pGDPA(dev, "vkFreeMemory");
    PFN_vkMapMemory pMM = (PFN_vkMapMemory)pGDPA(dev, "vkMapMemory");
    PFN_vkUnmapMemory pUM = (PFN_vkUnmapMemory)pGDPA(dev, "vkUnmapMemory");
    PFN_vkCreateBuffer pCB = (PFN_vkCreateBuffer)pGDPA(dev, "vkCreateBuffer");
    PFN_vkDestroyBuffer pDB = (PFN_vkDestroyBuffer)pGDPA(dev, "vkDestroyBuffer");
    PFN_vkGetBufferMemoryRequirements pGBMR = (PFN_vkGetBufferMemoryRequirements)pGDPA(dev, "vkGetBufferMemoryRequirements");
    PFN_vkBindBufferMemory pBBM = (PFN_vkBindBufferMemory)pGDPA(dev, "vkBindBufferMemory");
    PFN_vkCreateImage pCImg = (PFN_vkCreateImage)pGDPA(dev, "vkCreateImage");
    PFN_vkDestroyImage pDImg = (PFN_vkDestroyImage)pGDPA(dev, "vkDestroyImage");
    PFN_vkGetImageMemoryRequirements pGIMR = (PFN_vkGetImageMemoryRequirements)pGDPA(dev, "vkGetImageMemoryRequirements");
    PFN_vkBindImageMemory pBIM = (PFN_vkBindImageMemory)pGDPA(dev, "vkBindImageMemory");
    PFN_vkCreateCommandPool pCCP = (PFN_vkCreateCommandPool)pGDPA(dev, "vkCreateCommandPool");
    PFN_vkDestroyCommandPool pDCP = (PFN_vkDestroyCommandPool)pGDPA(dev, "vkDestroyCommandPool");
    PFN_vkAllocateCommandBuffers pACB = (PFN_vkAllocateCommandBuffers)pGDPA(dev, "vkAllocateCommandBuffers");
    PFN_vkFreeCommandBuffers pFCB = (PFN_vkFreeCommandBuffers)pGDPA(dev, "vkFreeCommandBuffers");
    PFN_vkBeginCommandBuffer pBCB = (PFN_vkBeginCommandBuffer)pGDPA(dev, "vkBeginCommandBuffer");
    PFN_vkEndCommandBuffer pECB = (PFN_vkEndCommandBuffer)pGDPA(dev, "vkEndCommandBuffer");
    PFN_vkCmdPipelineBarrier pPB = (PFN_vkCmdPipelineBarrier)pGDPA(dev, "vkCmdPipelineBarrier");
    PFN_vkCmdCopyBufferToImage pCB2I = (PFN_vkCmdCopyBufferToImage)pGDPA(dev, "vkCmdCopyBufferToImage");
    PFN_vkCmdCopyImageToBuffer pCI2B = (PFN_vkCmdCopyImageToBuffer)pGDPA(dev, "vkCmdCopyImageToBuffer");
    PFN_vkQueueSubmit pQS = (PFN_vkQueueSubmit)pGDPA(dev, "vkQueueSubmit");
    PFN_vkQueueWaitIdle pQWI = (PFN_vkQueueWaitIdle)pGDPA(dev, "vkQueueWaitIdle");
    PFN_vkDestroyDevice pDD = (PFN_vkDestroyDevice)pGDPA(dev, "vkDestroyDevice");

    VkQueue queue = VK_NULL_HANDLE; pGQ(dev, 0, 0, &queue);

    /* BC1 4x4 image + staging buffer */
    VkImageCreateInfo imci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, .extent = { 4, 4, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
    };
    VkImage img = VK_NULL_HANDLE;
    if (pCImg(dev, &imci, NULL, &img) != VK_SUCCESS) { fprintf(stderr, "vkCreateImage failed\n"); return 1; }
    VkMemoryRequirements imr; pGIMR(dev, img, &imr);
    VkMemoryAllocateInfo imai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = imr.size, .memoryTypeIndex = find_mem_type(&mp, imr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkDeviceMemory imem = VK_NULL_HANDLE; pAM(dev, &imai, NULL, &imem); pBIM(dev, img, imem, 0);

    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    VkBuffer buf = VK_NULL_HANDLE; pCB(dev, &bci, NULL, &buf);
    VkMemoryRequirements bmr; pGBMR(dev, buf, &bmr);
    uint32_t hv_idx = find_mem_type(&mp, bmr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo bmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = bmr.size, .memoryTypeIndex = hv_idx };
    VkDeviceMemory bmem = VK_NULL_HANDLE; pAM(dev, &bmai, NULL, &bmem); pBBM(dev, buf, bmem, 0);
    uint8_t *bp = NULL; pMM(dev, bmem, 0, 4096, 0, (void **)&bp);
    memset(bp, 0, 4096);
    /* BC1 solid red block: c0=0xF800 (red), c1=0x001F (blue), all indices=0 -> (255,0,0,255) */
    uint32_t bc1_blk[2] = { (0x001Fu << 16) | 0xF800u, 0x00000000u };
    memcpy(bp, bc1_blk, 8);

    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0 };
    VkCommandPool cpool = VK_NULL_HANDLE; pCCP(dev, &cpci, NULL, &cpool);
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cpool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cmd = VK_NULL_HANDLE; pACB(dev, &cbai, &cmd);

    /* Simulate Vulkan loader overwriting *(void**)cmd! */
    *(void **)cmd = (void *)&fake_loader_table[3];

    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    pBCB(cmd, &bi);
    VkImageMemoryBarrier bar = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = img,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT,
    };
    pPB(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &bar);
    VkBufferImageCopy bic = { .bufferOffset = 0, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 4, 4, 1 } };
    pCB2I(cmd, buf, img, VK_IMAGE_LAYOUT_GENERAL, 1, &bic);
    VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT };
    pPB(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    VkBufferImageCopy rd = { .bufferOffset = 256, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 4, 4, 1 } };
    pCI2B(cmd, img, VK_IMAGE_LAYOUT_GENERAL, buf, 1, &rd);
    pECB(cmd);

    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    pQS(queue, 1, &si, VK_NULL_HANDLE);
    pQWI(queue);

    uint8_t *px = bp + 256;
    int ok = (px[0] == 255 && px[1] == 0 && px[2] == 0 && px[3] == 255);
    printf("[R21 LoaderOverwrite] GPU=\"%s\" exts=%u BC1=(%u,%u,%u,%u) ExagearAuto=%s -> %s\n",
           props.deviceName, ext_cnt, px[0], px[1], px[2], px[3], hp, ok ? "PASS" : "FAIL");
    if (!ok) return 1;

    pFCB(dev, cpool, 1, &cmd);
    pUM(dev, bmem); pDB(dev, buf, NULL); pFM(dev, bmem, NULL);
    pDImg(dev, img, NULL); pFM(dev, imem, NULL);
    pDCP(dev, cpool, NULL);
    pDD(dev, NULL);
    pDI(inst, NULL);

    printf("SUITE22_R21_LOADER_OVERWRITE: PASS\n");
    return 0;
}
