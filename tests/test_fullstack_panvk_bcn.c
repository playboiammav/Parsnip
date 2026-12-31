/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>
#include <hardware/hwvulkan.h>

#define CHECK_VK(call) do { \
    VkResult _r = (call); \
    if (_r != VK_SUCCESS) { \
        fprintf(stderr, "VK ERROR %d at line %d (%s)\n", (int)_r, __LINE__, #call); \
        return 1; \
    } \
} while (0)

typedef struct {
    uint32_t w[4];
    uint32_t pos;
} BitWriter;

static void bw_init(BitWriter *bw) { memset(bw, 0, sizeof(*bw)); }
static void bw_put(BitWriter *bw, uint32_t val, uint32_t bits) {
    for (uint32_t i = 0; i < bits; ++i) {
        if ((val >> i) & 1u) bw->w[bw->pos >> 5] |= (1u << (bw->pos & 31u));
        bw->pos++;
    }
}

static float f16_to_f32(uint16_t h) {
    uint32_t sign = (uint32_t)(h >> 15) << 31;
    uint32_t exp = (h >> 10) & 0x1F;
    uint32_t mant = h & 0x3FF;
    uint32_t f;
    if (exp == 0) {
        if (mant == 0) f = sign;
        else {
            exp = 127 - 14;
            while ((mant & 0x400) == 0) { mant <<= 1; exp--; }
            mant &= 0x3FF;
            f = sign | (exp << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        f = sign | 0x7F800000u | (mant << 13);
    } else {
        f = sign | ((exp + 112) << 23) | (mant << 13);
    }
    float out; memcpy(&out, &f, 4); return out;
}

static uint32_t expand8_ref(uint32_t v, uint32_t bits) {
    if (bits >= 8u) return v & 0xFFu;
    return ((v << (8u - bits)) | (v >> (2u * bits - 8u))) & 0xFFu;
}

static bool close_u8(uint8_t a, uint8_t b, int tol) {
    int d = (int)a - (int)b;
    return d >= -tol && d <= tol;
}

typedef struct {
    VkPhysicalDevice phys;
    VkDevice dev;
    VkQueue queue;
    uint32_t qf;
    VkCommandPool cpool;
    VkPhysicalDeviceMemoryProperties mp;
    PFN_vkCreateBuffer CreateBuffer;
    PFN_vkDestroyBuffer DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements;
    PFN_vkBindBufferMemory BindBufferMemory;
    PFN_vkCreateImage CreateImage;
    PFN_vkDestroyImage DestroyImage;
    PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements;
    PFN_vkBindImageMemory BindImageMemory;
    PFN_vkCreateImageView CreateImageView;
    PFN_vkDestroyImageView DestroyImageView;
    PFN_vkAllocateMemory AllocateMemory;
    PFN_vkFreeMemory FreeMemory;
    PFN_vkMapMemory MapMemory;
    PFN_vkUnmapMemory UnmapMemory;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers;
    PFN_vkFreeCommandBuffers FreeCommandBuffers;
    PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
    PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage;
    PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer;
    PFN_vkQueueSubmit QueueSubmit;
    PFN_vkQueueWaitIdle QueueWaitIdle;
} Ctx;

static uint32_t find_mem(const Ctx *c, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < c->mp.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) && ((c->mp.memoryTypes[i].propertyFlags & req) == req))
            return i;
    }
    return UINT32_MAX;
}

static int run_bcn_test(
    Ctx *c, VkFormat fmt, const void *src_blocks, size_t src_bytes,
    void *dst_pixels, size_t dst_bytes)
{
    VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

    VkBuffer sbuf; VkDeviceMemory smem;
    VkBufferCreateInfo bci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = src_bytes, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    CHECK_VK(c->CreateBuffer(c->dev, &bci, NULL, &sbuf));
    VkMemoryRequirements mr; c->GetBufferMemoryRequirements(c->dev, sbuf, &mr);
    VkMemoryAllocateInfo mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = mr.size, .memoryTypeIndex = find_mem(c, mr.memoryTypeBits, host),
    };
    CHECK_VK(c->AllocateMemory(c->dev, &mai, NULL, &smem));
    CHECK_VK(c->BindBufferMemory(c->dev, sbuf, smem, 0));
    void *ptr = NULL;
    CHECK_VK(c->MapMemory(c->dev, smem, 0, src_bytes, 0, &ptr));
    memcpy(ptr, src_blocks, src_bytes);
    c->UnmapMemory(c->dev, smem);

    VkBuffer dbuf; VkDeviceMemory dmem;
    bci.size = dst_bytes; bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    CHECK_VK(c->CreateBuffer(c->dev, &bci, NULL, &dbuf));
    c->GetBufferMemoryRequirements(c->dev, dbuf, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(c, mr.memoryTypeBits, host);
    CHECK_VK(c->AllocateMemory(c->dev, &mai, NULL, &dmem));
    CHECK_VK(c->BindBufferMemory(c->dev, dbuf, dmem, 0));

    VkImage img; VkDeviceMemory imem;
    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .format = fmt,
        .extent = { 4, 4, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    CHECK_VK(c->CreateImage(c->dev, &ici, NULL, &img));
    c->GetImageMemoryRequirements(c->dev, img, &mr);
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = find_mem(c, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    CHECK_VK(c->AllocateMemory(c->dev, &mai, NULL, &imem));
    CHECK_VK(c->BindImageMemory(c->dev, img, imem, 0));

    VkCommandBuffer cmd;
    VkCommandBufferAllocateInfo cbai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = c->cpool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1,
    };
    CHECK_VK(c->AllocateCommandBuffers(c->dev, &cbai, &cmd));
    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK_VK(c->BeginCommandBuffer(cmd, &cbbi));

    VkImageMemoryBarrier bar = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
    };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          0, 0, NULL, 0, NULL, 1, &bar);

    VkBufferImageCopy reg = {
        .bufferOffset = 0,
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { 4, 4, 1 },
    };
    c->CmdCopyBufferToImage(cmd, sbuf, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);

    bar.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    bar.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    bar.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    bar.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          0, 0, NULL, 0, NULL, 1, &bar);

    c->CmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dbuf, 1, &reg);
    CHECK_VK(c->EndCommandBuffer(cmd));

    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    CHECK_VK(c->QueueSubmit(c->queue, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(c->QueueWaitIdle(c->queue));

    CHECK_VK(c->MapMemory(c->dev, dmem, 0, dst_bytes, 0, &ptr));
    memcpy(dst_pixels, ptr, dst_bytes);
    c->UnmapMemory(c->dev, dmem);

    c->FreeCommandBuffers(c->dev, c->cpool, 1, &cmd);
    c->DestroyImage(c->dev, img, NULL);
    c->FreeMemory(c->dev, imem, NULL);
    c->DestroyBuffer(c->dev, sbuf, NULL); c->FreeMemory(c->dev, smem, NULL);
    c->DestroyBuffer(c->dev, dbuf, NULL); c->FreeMemory(c->dev, dmem, NULL);
    return 0;
}

int main(int argc, char **argv) {
    const char *panvk_path = (argc > 1) ? argv[1] :
        "/data/local/tmp/mali_release/panvk_mali_kbase_v9/vulkan.panvk_kbase.so";
    const char *layer_path = (argc > 2) ? argv[2] :
        "/data/local/tmp/mali_release/mali_compat_layer/libVkLayer_mali_compat.so";

    /* Preload stock Android system libs for HAL */
    dlopen("/system/lib64/libnativewindow.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/liblog.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/libsync.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/libhardware.so", RTLD_NOW | RTLD_GLOBAL);

    /* 1. Open PanVK r2 via Android HAL HMI (ZERO Arm libGLES_mali.so / libvulkan.so!) */
    void *panvk_lib = dlopen(panvk_path, RTLD_NOW | RTLD_LOCAL);
    void *layer_lib = dlopen(layer_path, RTLD_NOW | RTLD_LOCAL);
    if (!panvk_lib || !layer_lib) {
        fprintf(stderr, "dlopen failed: panvk=%p layer=%p (%s)\n", panvk_lib, layer_lib, dlerror());
        return 1;
    }

    hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(panvk_lib, HAL_MODULE_INFO_SYM_AS_STR);
    hw_device_t *hwdev = NULL;
    if (!hmi || hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, &hwdev) != 0 || !hwdev) {
        fprintf(stderr, "PanVK HMI open failed\n");
        return 1;
    }
    hwvulkan_device_t *vkdev = (hwvulkan_device_t *)hwdev;
    PFN_vkGetInstanceProcAddr panvk_gipa = vkdev->GetInstanceProcAddr;

    /* 2. Negotiate libVkLayer_mali_compat.so and chain directly on top of PanVK */
    PFN_vkNegotiateLoaderLayerInterfaceVersion neg =
        (PFN_vkNegotiateLoaderLayerInterfaceVersion)dlsym(layer_lib, "vkNegotiateLoaderLayerInterfaceVersion");
    VkNegotiateLayerInterface nli = {
        .sType = LAYER_NEGOTIATE_INTERFACE_STRUCT,
        .loaderLayerInterfaceVersion = 2,
    };
    CHECK_VK(neg(&nli));
    PFN_vkGetInstanceProcAddr lgipa = nli.pfnGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr lgdpa = nli.pfnGetDeviceProcAddr;

    VkLayerInstanceLink ilink = { .pNext = NULL, .pfnNextGetInstanceProcAddr = panvk_gipa };
    VkLayerInstanceCreateInfo lici = {
        .sType = VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO,
        .function = VK_LAYER_LINK_INFO,
        .u.pLayerInfo = &ilink,
    };
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "fullstack_panvk_bcn",
        .apiVersion = VK_API_VERSION_1_3,
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pNext = &lici,
        .pApplicationInfo = &app,
    };
    PFN_vkCreateInstance pCreateInst = (PFN_vkCreateInstance)lgipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(pCreateInst(&ici, NULL, &inst));

    PFN_vkEnumeratePhysicalDevices pEnumPhys = (PFN_vkEnumeratePhysicalDevices)lgipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties pGetProps = (PFN_vkGetPhysicalDeviceProperties)lgipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceFeatures pGetFeats = (PFN_vkGetPhysicalDeviceFeatures)lgipa(inst, "vkGetPhysicalDeviceFeatures");
    PFN_vkGetPhysicalDeviceQueueFamilyProperties pGetQF = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)lgipa(inst, "vkGetPhysicalDeviceQueueFamilyProperties");
    PFN_vkGetPhysicalDeviceMemoryProperties pGetMP = (PFN_vkGetPhysicalDeviceMemoryProperties)lgipa(inst, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkCreateDevice pCreateDev = (PFN_vkCreateDevice)lgipa(inst, "vkCreateDevice");
    PFN_vkDestroyInstance pDestroyInst = (PFN_vkDestroyInstance)lgipa(inst, "vkDestroyInstance");

    uint32_t ndev = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(pEnumPhys(inst, &ndev, &phys));

    VkPhysicalDeviceProperties props; pGetProps(phys, &props);
    VkPhysicalDeviceFeatures feats; pGetFeats(phys, &feats);
    printf("Full Open-Source Stack: %s (API %u.%u.%u) + VK_LAYER_MALI_compat\n",
           props.deviceName,
           VK_API_VERSION_MAJOR(props.apiVersion),
           VK_API_VERSION_MINOR(props.apiVersion),
           VK_API_VERSION_PATCH(props.apiVersion));
    printf("Spoofed textureCompressionBC = %s\n", feats.textureCompressionBC ? "TRUE" : "FALSE");
    if (!feats.textureCompressionBC) return 1;

    uint32_t qc = 8; VkQueueFamilyProperties qp[8];
    pGetQF(phys, &qc, qp);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qc; ++i) {
        if (qp[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qf = i; break; }
    }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo dqci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio,
    };
    VkPhysicalDeviceFeatures req_feats = { .textureCompressionBC = VK_TRUE };
    PFN_vkGetDeviceProcAddr panvk_gdpa = (PFN_vkGetDeviceProcAddr)panvk_gipa(inst, "vkGetDeviceProcAddr");
    VkLayerDeviceLink dlink = {
        .pNext = NULL,
        .pfnNextGetInstanceProcAddr = panvk_gipa,
        .pfnNextGetDeviceProcAddr = panvk_gdpa,
    };
    VkLayerDeviceCreateInfo ldci = {
        .sType = VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO,
        .function = VK_LAYER_LINK_INFO,
        .u.pLayerInfo = &dlink,
    };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &ldci,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci,
        .pEnabledFeatures = &req_feats,
    };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK_VK(pCreateDev(phys, &dci, NULL, &dev));

    Ctx c = { .phys = phys, .dev = dev, .qf = qf };
    pGetMP(phys, &c.mp);
#define LD(n) c.n = (PFN_vk##n)lgdpa(dev, "vk" #n)
    LD(CreateBuffer); LD(DestroyBuffer); LD(GetBufferMemoryRequirements); LD(BindBufferMemory);
    LD(CreateImage); LD(DestroyImage); LD(GetImageMemoryRequirements); LD(BindImageMemory);
    LD(CreateImageView); LD(DestroyImageView);
    LD(AllocateMemory); LD(FreeMemory); LD(MapMemory); LD(UnmapMemory);
    LD(AllocateCommandBuffers); LD(FreeCommandBuffers); LD(BeginCommandBuffer); LD(EndCommandBuffer);
    LD(CmdPipelineBarrier); LD(CmdCopyBufferToImage); LD(CmdCopyImageToBuffer);
    LD(QueueSubmit); LD(QueueWaitIdle);
#undef LD
    PFN_vkGetDeviceQueue pGetQ = (PFN_vkGetDeviceQueue)lgdpa(dev, "vkGetDeviceQueue");
    PFN_vkCreateCommandPool pCreateCP = (PFN_vkCreateCommandPool)lgdpa(dev, "vkCreateCommandPool");
    PFN_vkDestroyCommandPool pDestroyCP = (PFN_vkDestroyCommandPool)lgdpa(dev, "vkDestroyCommandPool");
    PFN_vkDestroyDevice pDestroyDev = (PFN_vkDestroyDevice)lgdpa(dev, "vkDestroyDevice");

    pGetQ(dev, qf, 0, &c.queue);
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qf };
    CHECK_VK(pCreateCP(dev, &cpci, NULL, &c.cpool));

    int failures = 0;

    /* 1. BC1_RGBA on PanVK */
    {
        uint32_t blk[2] = { (0x001Fu << 16) | 0xF800u, 0xE4E4E4E4u };
        uint8_t px[16 * 4];
        CHECK_VK(run_bcn_test(&c, VK_FORMAT_BC1_RGBA_UNORM_BLOCK, blk, 8, px, sizeof(px)));
        bool ok = (px[0]==255 && px[2]==0 && px[3]==255 && px[4]==0 && px[6]==255 &&
                   close_u8(px[8], 170, 1) && close_u8(px[10], 85, 1));
        printf("[PanVK+BC1]  px0=(%u,%u,%u,%u) px2=(%u,%u,%u,%u) -> %s\n",
               px[0],px[1],px[2],px[3], px[8],px[9],px[10],px[11], ok?"PASS":"FAIL");
        if (!ok) failures++;
    }

    /* 2. BC3 on PanVK */
    {
        uint32_t a_bits = (0u) | (1u << 3) | (2u << 6) | (3u << 9);
        uint32_t blk[4] = { (a_bits << 16) | (70u << 8) | 210u, 0u, (0x001Fu << 16) | 0xF800u, 0xE4E4E4E4u };
        uint8_t px[16 * 4];
        CHECK_VK(run_bcn_test(&c, VK_FORMAT_BC3_UNORM_BLOCK, blk, 16, px, sizeof(px)));
        bool ok = (px[3]==210 && px[7]==70 && close_u8(px[11], 190, 1) && close_u8(px[15], 170, 1));
        printf("[PanVK+BC3]  alphas=(%u,%u,%u,%u) -> %s\n", px[3],px[7],px[11],px[15], ok?"PASS":"FAIL");
        if (!ok) failures++;
    }

    /* 3. BC5_UNORM on PanVK */
    {
        uint32_t codes = (0u) | (1u << 3) | (2u << 6) | (3u << 9);
        uint32_t blk[4] = { (codes << 16) | (70u << 8) | 210u, 0u, (codes << 16) | (200u << 8) | 100u, 0u };
        uint8_t px[16 * 2];
        CHECK_VK(run_bcn_test(&c, VK_FORMAT_BC5_UNORM_BLOCK, blk, 16, px, sizeof(px)));
        bool ok = (px[0]==210 && px[1]==100 && px[2]==70 && px[3]==200 &&
                   close_u8(px[4], 190, 1) && close_u8(px[5], 120, 1));
        printf("[PanVK+BC5]  rg[0..2]=(%u,%u)(%u,%u)(%u,%u) -> %s\n",
               px[0],px[1],px[2],px[3],px[4],px[5], ok?"PASS":"FAIL");
        if (!ok) failures++;
    }

    /* 4. BC6H_UFLOAT on PanVK */
    {
        BitWriter bw; bw_init(&bw);
        bw_put(&bw, 3u, 5); bw_put(&bw, 512u, 10); bw_put(&bw, 0u, 10); bw_put(&bw, 256u, 10);
        bw_put(&bw, 1023u, 10); bw_put(&bw, 512u, 10); bw_put(&bw, 0u, 10);
        bw_put(&bw, 0u, 3); bw_put(&bw, 15u, 4);
        uint16_t f16[16 * 4];
        CHECK_VK(run_bcn_test(&c, VK_FORMAT_BC6H_UFLOAT_BLOCK, bw.w, 16, f16, sizeof(f16)));
        float r0 = f16_to_f32(f16[0]), r1 = f16_to_f32(f16[4]);
        bool ok = (fabsf(r0 - 1.515f) < 0.02f && fabsf(r1 - 65504.0f) < 100.0f);
        printf("[PanVK+BC6H] px0.r=%.3f px1.r=%.1f -> %s\n", r0, r1, ok?"PASS":"FAIL");
        if (!ok) failures++;
    }

    /* 5. BC7 Mode 6 & Mode 7 on PanVK */
    {
        uint8_t px[16 * 4];
        BitWriter bw;

        /* Mode 6 */
        bw_init(&bw);
        bw_put(&bw, 1u << 6, 7);
        bw_put(&bw, 127u, 7); bw_put(&bw, 0u, 7);
        bw_put(&bw, 0u, 7);   bw_put(&bw, 127u, 7);
        bw_put(&bw, 64u, 7);  bw_put(&bw, 64u, 7);
        bw_put(&bw, 127u, 7); bw_put(&bw, 64u, 7);
        bw_put(&bw, 1u, 1);   bw_put(&bw, 0u, 1);
        bw_put(&bw, 0u, 3);   bw_put(&bw, 15u, 4);
        CHECK_VK(run_bcn_test(&c, VK_FORMAT_BC7_UNORM_BLOCK, bw.w, 16, px, sizeof(px)));
        bool ok_m6 = (px[0]==255 && px[1]==1 && px[2]==129 && px[3]==255 &&
                      px[4]==0 && px[5]==254 && px[6]==128 && px[7]==128);

        /* Mode 7 */
        bw_init(&bw);
        bw_put(&bw, 1u << 7, 8); bw_put(&bw, 0u, 6);
        bw_put(&bw, 31u, 5); bw_put(&bw, 31u, 5); bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);
        bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);  bw_put(&bw, 31u, 5); bw_put(&bw, 31u, 5);
        bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);
        bw_put(&bw, 31u, 5); bw_put(&bw, 31u, 5); bw_put(&bw, 16u, 5); bw_put(&bw, 16u, 5);
        bw_put(&bw, 0xFu, 4);
        CHECK_VK(run_bcn_test(&c, VK_FORMAT_BC7_UNORM_BLOCK, bw.w, 16, px, sizeof(px)));
        uint32_t hi = expand8_ref((31u << 1) | 1u, 6);
        uint32_t lo = expand8_ref(1u, 6);
        uint32_t mid = expand8_ref((16u << 1) | 1u, 6);
        bool ok_m7 = (px[0]==hi && px[1]==lo && px[3]==hi && px[8]==lo && px[9]==hi && px[11]==mid);

        printf("[PanVK+BC7]  M6=%s M7=%s -> %s\n", ok_m6?"OK":"ERR", ok_m7?"OK":"ERR", (ok_m6&&ok_m7)?"PASS":"FAIL");
        if (!(ok_m6 && ok_m7)) failures++;
    }

    pDestroyCP(dev, c.cpool, NULL);
    pDestroyDev(dev, NULL);
    pDestroyInst(inst, NULL);
    hwdev->close(hwdev);
    dlclose(layer_lib);
    dlclose(panvk_lib);

    printf("FULL OPEN-SOURCE STACK RESULT: %s (failures=%d)\n", failures == 0 ? "ALL PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
