/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <hardware/hwvulkan.h>

#define CHECK_VK(call) do { \
    VkResult _r = (call); \
    if (_r != VK_SUCCESS) { \
        fprintf(stderr, "VK ERROR %d at line %d (%s)\n", (int)_r, __LINE__, #call); \
        return 1; \
    } \
} while (0)

static uint32_t find_mem(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i)
        if ((bits & (1u << i)) && ((mp->memoryTypes[i].propertyFlags & req) == req)) return i;
    return UINT32_MAX;
}

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] :
        "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r4.stripped.so";

    dlopen("/system/lib64/libnativewindow.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/liblog.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/libsync.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/libhardware.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/libz.so", RTLD_NOW | RTLD_GLOBAL);

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
    hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
    hw_device_t *hwdev = NULL;
    if (!hmi || hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, &hwdev) != 0) return 1;
    hwvulkan_device_t *vkdev = (hwvulkan_device_t *)hwdev;
    PFN_vkGetInstanceProcAddr gipa = vkdev->GetInstanceProcAddr;

    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "r4_feat", .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(vkdev->CreateInstance(&ici, NULL, &inst));

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties pProps = (PFN_vkGetPhysicalDeviceProperties)gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceQueueFamilyProperties pQF = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)gipa(inst, "vkGetPhysicalDeviceQueueFamilyProperties");
    PFN_vkGetPhysicalDeviceMemoryProperties pMP = (PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkCreateDevice pCreateDev = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkDestroyInstance pDestroyInst = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");

    uint32_t nd = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(pEnum(inst, &nd, &phys));
    VkPhysicalDeviceProperties props; pProps(phys, &props);

    const char *spoof = getenv("PARSNIP_SPOOF");
    printf("[R4 SPOOF]         PARSNIP_SPOOF=%s -> vendorID=0x%04x deviceID=0x%04x name=\"%s\"\n",
           spoof ? spoof : "(none)", props.vendorID, props.deviceID, props.deviceName);
    if (spoof && strcmp(spoof, "amd") == 0) {
        if (props.vendorID != 0x1002 || props.deviceID != 0x73DF) {
            fprintf(stderr, "SPOOF FAILED!\n"); return 1;
        }
    }

    uint32_t qc = 8; VkQueueFamilyProperties qp[8]; pQF(phys, &qc, qp);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qc; ++i)
        if ((qp[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
            (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) { qf = i; break; }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo dqci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio };
    VkPhysicalDeviceFeatures req = { .textureCompressionBC = VK_TRUE };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci, .pEnabledFeatures = &req };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK_VK(pCreateDev(phys, &dci, NULL, &dev));

    VkPhysicalDeviceMemoryProperties mp; pMP(phys, &mp);
    VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

#define D(n) PFN_vk##n p##n = (PFN_vk##n)gdpa(dev, "vk" #n)
    D(GetDeviceQueue); D(CreateCommandPool); D(DestroyCommandPool); D(DestroyDevice);
    D(CreateBuffer); D(DestroyBuffer); D(GetBufferMemoryRequirements); D(BindBufferMemory);
    D(CreateImage); D(DestroyImage); D(GetImageMemoryRequirements); D(BindImageMemory);
    D(AllocateMemory); D(FreeMemory); D(MapMemory); D(UnmapMemory);
    D(AllocateCommandBuffers); D(FreeCommandBuffers); D(BeginCommandBuffer); D(EndCommandBuffer);
    D(CmdPipelineBarrier); D(CmdCopyBufferToImage); D(CmdCopyImage); D(CmdBlitImage); D(CmdCopyImageToBuffer);
    D(QueueSubmit); D(QueueWaitIdle);
#undef D

    VkQueue q; pGetDeviceQueue(dev, qf, 0, &q);
    VkCommandPool cp;
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qf };
    CHECK_VK(pCreateCommandPool(dev, &cpci, NULL, &cp));

    /* Upload a 4x4 BC1 block (pure red at px0, pure blue at px1) */
    uint32_t bc1_blk[2] = { (0x001Fu << 16) | 0xF800u, 0xE4E4E4E4u };
    VkBuffer sbuf, rb_copy, rb_blit; VkDeviceMemory smem, rcmem, rbmem;
    VkMemoryRequirements mr; VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 8, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    CHECK_VK(pCreateBuffer(dev, &bci, NULL, &sbuf));
    pGetBufferMemoryRequirements(dev, sbuf, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, host);
    CHECK_VK(pAllocateMemory(dev, &mai, NULL, &smem)); CHECK_VK(pBindBufferMemory(dev, sbuf, smem, 0));
    void *ptr = NULL; CHECK_VK(pMapMemory(dev, smem, 0, 8, 0, &ptr)); memcpy(ptr, bc1_blk, 8); pUnmapMemory(dev, smem);

    bci.size = 4 * 4 * 4; bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    CHECK_VK(pCreateBuffer(dev, &bci, NULL, &rb_copy));
    pGetBufferMemoryRequirements(dev, rb_copy, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, host);
    CHECK_VK(pAllocateMemory(dev, &mai, NULL, &rcmem)); CHECK_VK(pBindBufferMemory(dev, rb_copy, rcmem, 0));

    bci.size = 8 * 8 * 4;
    CHECK_VK(pCreateBuffer(dev, &bci, NULL, &rb_blit));
    pGetBufferMemoryRequirements(dev, rb_blit, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, host);
    CHECK_VK(pAllocateMemory(dev, &mai, NULL, &rbmem)); CHECK_VK(pBindBufferMemory(dev, rb_blit, rbmem, 0));

    /* Create imgA (4x4 BC1), imgB (4x4 BC1 copy target), imgC (8x8 RGBA8 blit target) */
    VkImage imgA, imgB, imgC; VkDeviceMemory memA, memB, memC;
    VkImageCreateInfo imci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, .extent = { 4, 4, 1 },
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    CHECK_VK(pCreateImage(dev, &imci, NULL, &imgA));
    pGetImageMemoryRequirements(dev, imgA, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    CHECK_VK(pAllocateMemory(dev, &mai, NULL, &memA)); CHECK_VK(pBindImageMemory(dev, imgA, memA, 0));

    CHECK_VK(pCreateImage(dev, &imci, NULL, &imgB));
    pGetImageMemoryRequirements(dev, imgB, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    CHECK_VK(pAllocateMemory(dev, &mai, NULL, &memB)); CHECK_VK(pBindImageMemory(dev, imgB, memB, 0));

    imci.format = VK_FORMAT_R8G8B8A8_UNORM; imci.extent = (VkExtent3D){ 8, 8, 1 };
    CHECK_VK(pCreateImage(dev, &imci, NULL, &imgC));
    pGetImageMemoryRequirements(dev, imgC, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    CHECK_VK(pAllocateMemory(dev, &mai, NULL, &memC)); CHECK_VK(pBindImageMemory(dev, imgC, memC, 0));

    VkCommandBuffer cmd;
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    CHECK_VK(pAllocateCommandBuffers(dev, &cbai, &cmd));
    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK_VK(pBeginCommandBuffer(cmd, &cbbi));

    VkImageMemoryBarrier bars[3] = {
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = imgA, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT },
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = imgB, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT },
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = imgC, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT },
    };
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 3, bars);

    VkBufferImageCopy up = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 4, 4, 1 } };
    pCmdCopyBufferToImage(cmd, sbuf, imgA, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &up);

    bars[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; bars[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    bars[0].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; bars[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &bars[0]);

    /* 1. vkCmdCopyImage (BC1 -> BC1) */
    VkImageCopy ic = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .extent = { 4, 4, 1 },
    };
    pCmdCopyImage(cmd, imgA, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, imgB, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ic);

    /* 2. vkCmdBlitImage (BC1 4x4 -> RGBA8 8x8, NEAREST) */
    VkImageBlit ib = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = { {0, 0, 0}, {4, 4, 1} },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = { {0, 0, 0}, {8, 8, 1} },
    };
    pCmdBlitImage(cmd, imgA, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, imgC, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ib, VK_FILTER_NEAREST);

    bars[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; bars[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    bars[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; bars[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    bars[2].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; bars[2].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    bars[2].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; bars[2].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 2, &bars[1]);

    pCmdCopyImageToBuffer(cmd, imgB, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb_copy, 1, &up);
    VkBufferImageCopy dn8 = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 8, 8, 1 } };
    pCmdCopyImageToBuffer(cmd, imgC, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb_blit, 1, &dn8);
    CHECK_VK(pEndCommandBuffer(cmd));

    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    CHECK_VK(pQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(pQueueWaitIdle(q));

    uint8_t *cp_px = NULL, *bl_px = NULL;
    CHECK_VK(pMapMemory(dev, rcmem, 0, 64, 0, (void **)&cp_px));
    CHECK_VK(pMapMemory(dev, rbmem, 0, 256, 0, (void **)&bl_px));

    bool ok_copy = (cp_px[0]==255 && cp_px[1]==0 && cp_px[2]==0 && cp_px[3]==255 &&
                    cp_px[4]==0 && cp_px[5]==0 && cp_px[6]==255 && cp_px[7]==255);
    /* 4x4 -> 8x8 nearest blit: (0,0) and (1,0) = red (src 0,0), (2,0) and (3,0) = blue (src 1,0) */
    bool ok_blit = (bl_px[0]==255 && bl_px[2]==0 && bl_px[3]==255 &&
                    bl_px[4]==255 && bl_px[6]==0 && bl_px[7]==255 &&
                    bl_px[8]==0 && bl_px[10]==255 && bl_px[11]==255 &&
                    bl_px[12]==0 && bl_px[14]==255 && bl_px[15]==255);

    printf("[R4 BCn CopyImage] px0=(%u,%u,%u,%u) px1=(%u,%u,%u,%u) -> %s\n",
           cp_px[0],cp_px[1],cp_px[2],cp_px[3], cp_px[4],cp_px[5],cp_px[6],cp_px[7], ok_copy?"PASS":"FAIL");
    printf("[R4 BCn BlitImage] (0,0)=(%u,%u,%u,%u) (2,0)=(%u,%u,%u,%u) -> %s\n",
           bl_px[0],bl_px[1],bl_px[2],bl_px[3], bl_px[8],bl_px[9],bl_px[10],bl_px[11], ok_blit?"PASS":"FAIL");

    pUnmapMemory(dev, rcmem); pUnmapMemory(dev, rbmem);
    pFreeCommandBuffers(dev, cp, 1, &cmd);
    pDestroyImage(dev, imgA, NULL); pFreeMemory(dev, memA, NULL);
    pDestroyImage(dev, imgB, NULL); pFreeMemory(dev, memB, NULL);
    pDestroyImage(dev, imgC, NULL); pFreeMemory(dev, memC, NULL);
    pDestroyBuffer(dev, sbuf, NULL); pFreeMemory(dev, smem, NULL);
    pDestroyBuffer(dev, rb_copy, NULL); pFreeMemory(dev, rcmem, NULL);
    pDestroyBuffer(dev, rb_blit, NULL); pFreeMemory(dev, rbmem, NULL);
    pDestroyCommandPool(dev, cp, NULL);
    pDestroyDevice(dev, NULL);
    pDestroyInst(inst, NULL);
    hwdev->close(hwdev);
    dlclose(lib);
    return (ok_copy && ok_blit) ? 0 : 1;
}
