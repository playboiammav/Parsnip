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

#define CHECK_VK(call) do { \
    VkResult _r = (call); \
    if (_r != VK_SUCCESS) { \
        fprintf(stderr, "VK ERROR %d at line %d (%s)\n", (int)_r, __LINE__, #call); \
        return 1; \
    } \
} while (0)

/* ==================== Bit Writer Helper ==================== */
typedef struct {
    uint32_t w[4];
    uint32_t pos;
} BitWriter;

static void bw_init(BitWriter *bw) { memset(bw, 0, sizeof(*bw)); }
static void bw_put(BitWriter *bw, uint32_t val, uint32_t bits) {
    for (uint32_t i = 0; i < bits; ++i) {
        if ((val >> i) & 1u) {
            bw->w[bw->pos >> 5] |= (1u << (bw->pos & 31u));
        }
        bw->pos++;
    }
}

static float f16_to_f32(uint16_t h) {
    uint32_t sign = (uint32_t)(h >> 15) << 31;
    uint32_t exp = (h >> 10) & 0x1F;
    uint32_t mant = h & 0x3FF;
    uint32_t f;
    if (exp == 0) {
        if (mant == 0) { f = sign; }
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
    float out;
    memcpy(&out, &f, 4);
    return out;
}

/* ==================== CPU Reference Helpers ==================== */
static void unpack565_u8(uint16_t c, uint8_t out[3]) {
    uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    out[0] = (uint8_t)((r << 3) | (r >> 2));
    out[1] = (uint8_t)((g << 2) | (g >> 4));
    out[2] = (uint8_t)((b << 3) | (b >> 2));
}

static uint32_t expand8_ref(uint32_t v, uint32_t bits) {
    if (bits >= 8u) return v & 0xFFu;
    return ((v << (8u - bits)) | (v >> (2u * bits - 8u))) & 0xFFu;
}

static uint8_t interp_u8_ref(uint32_t e0, uint32_t e1, uint32_t w) {
    return (uint8_t)(((64u - w) * e0 + w * e1 + 32u) >> 6u);
}

/* ==================== Vulkan Test Harness ==================== */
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

static int run_bcn_upload_readback(
    Ctx *c, VkFormat fmt, uint32_t w, uint32_t h, uint32_t mips,
    uint32_t target_mip, const void *src_blocks, size_t src_bytes,
    void *dst_pixels, size_t dst_bytes)
{
    VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

    /* Src buffer */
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

    /* Dst readback buffer */
    VkBuffer dbuf; VkDeviceMemory dmem;
    bci.size = dst_bytes; bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    CHECK_VK(c->CreateBuffer(c->dev, &bci, NULL, &dbuf));
    c->GetBufferMemoryRequirements(c->dev, dbuf, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(c, mr.memoryTypeBits, host);
    CHECK_VK(c->AllocateMemory(c->dev, &mai, NULL, &dmem));
    CHECK_VK(c->BindBufferMemory(c->dev, dbuf, dmem, 0));

    /* BCn Image */
    VkImage img; VkDeviceMemory imem;
    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .format = fmt,
        .extent = { w, h, 1 }, .mipLevels = mips, .arrayLayers = 1,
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

    /* Also verify VkImageView creation succeeds for the BCn format (incl. SRGB) */
    VkImageView view;
    VkImageViewCreateInfo ivci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmt,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1 },
    };
    CHECK_VK(c->CreateImageView(c->dev, &ivci, NULL, &view));

    uint32_t mw = w >> target_mip; if (mw == 0) mw = 1;
    uint32_t mh = h >> target_mip; if (mh == 0) mh = 1;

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
        .image = img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, target_mip, 1, 0, 1 },
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
    };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          0, 0, NULL, 0, NULL, 1, &bar);

    VkBufferImageCopy reg = {
        .bufferOffset = 0,
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, target_mip, 0, 1 },
        .imageExtent = { mw, mh, 1 },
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
    c->DestroyImageView(c->dev, view, NULL);
    c->DestroyImage(c->dev, img, NULL);
    c->FreeMemory(c->dev, imem, NULL);
    c->DestroyBuffer(c->dev, sbuf, NULL); c->FreeMemory(c->dev, smem, NULL);
    c->DestroyBuffer(c->dev, dbuf, NULL); c->FreeMemory(c->dev, dmem, NULL);
    return 0;
}

static bool close_u8(uint8_t a, uint8_t b, int tol) {
    int d = (int)a - (int)b;
    return d >= -tol && d <= tol;
}

int main(int argc, char **argv) {
    const char *layer_path = (argc > 1) ? argv[1] :
        "/data/local/tmp/mali_vk_layer/libVkLayer_mali_compat.so";

    void *vklib = dlopen("/system/lib64/libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    void *layer = dlopen(layer_path, RTLD_NOW | RTLD_LOCAL);
    if (!vklib || !layer) {
        fprintf(stderr, "dlopen failed: vk=%p layer=%p (%s)\n", vklib, layer, dlerror());
        return 1;
    }

    PFN_vkGetInstanceProcAddr drv_gipa = (PFN_vkGetInstanceProcAddr)dlsym(vklib, "vkGetInstanceProcAddr");
    PFN_vkNegotiateLoaderLayerInterfaceVersion neg =
        (PFN_vkNegotiateLoaderLayerInterfaceVersion)dlsym(layer, "vkNegotiateLoaderLayerInterfaceVersion");

    VkNegotiateLayerInterface nli = {
        .sType = LAYER_NEGOTIATE_INTERFACE_STRUCT,
        .loaderLayerInterfaceVersion = 2,
    };
    CHECK_VK(neg(&nli));
    PFN_vkGetInstanceProcAddr lgipa = nli.pfnGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr lgdpa = nli.pfnGetDeviceProcAddr;

    VkLayerInstanceLink ilink = { .pNext = NULL, .pfnNextGetInstanceProcAddr = drv_gipa };
    VkLayerInstanceCreateInfo lici = {
        .sType = VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO,
        .function = VK_LAYER_LINK_INFO,
        .u.pLayerInfo = &ilink,
    };
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "bcn_e2e", .apiVersion = VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pNext = &lici, .pApplicationInfo = &app };
    PFN_vkCreateInstance pCreateInst = (PFN_vkCreateInstance)lgipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(pCreateInst(&ici, NULL, &inst));

    PFN_vkEnumeratePhysicalDevices pEnumPhys = (PFN_vkEnumeratePhysicalDevices)lgipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceFeatures pGetFeats = (PFN_vkGetPhysicalDeviceFeatures)lgipa(inst, "vkGetPhysicalDeviceFeatures");
    PFN_vkGetPhysicalDeviceFormatProperties pGetFmtProps = (PFN_vkGetPhysicalDeviceFormatProperties)lgipa(inst, "vkGetPhysicalDeviceFormatProperties");
    PFN_vkGetPhysicalDeviceQueueFamilyProperties pGetQF = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)lgipa(inst, "vkGetPhysicalDeviceQueueFamilyProperties");
    PFN_vkGetPhysicalDeviceMemoryProperties pGetMP = (PFN_vkGetPhysicalDeviceMemoryProperties)lgipa(inst, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkCreateDevice pCreateDev = (PFN_vkCreateDevice)lgipa(inst, "vkCreateDevice");
    PFN_vkDestroyInstance pDestroyInst = (PFN_vkDestroyInstance)lgipa(inst, "vkDestroyInstance");

    uint32_t ndev = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(pEnumPhys(inst, &ndev, &phys));

    VkPhysicalDeviceFeatures feats; pGetFeats(phys, &feats);
    printf("Spoofed textureCompressionBC = %s\n", feats.textureCompressionBC ? "TRUE" : "FALSE");
    if (!feats.textureCompressionBC) return 1;

    /* Verify all 16 BCn VkFormat codes 131..146 advertise SAMPLED_IMAGE + TRANSFER_DST */
    int fmt_ok = 0;
    for (int f = VK_FORMAT_BC1_RGB_UNORM_BLOCK; f <= VK_FORMAT_BC7_SRGB_BLOCK; ++f) {
        VkFormatProperties fp;
        pGetFmtProps(phys, (VkFormat)f, &fp);
        if ((fp.optimalTilingFeatures & (VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT)) ==
            (VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT)) {
            fmt_ok++;
        }
    }
    printf("BCn format properties advertised: %d/16\n", fmt_ok);
    if (fmt_ok != 16) return 1;

    uint32_t qc = 8; VkQueueFamilyProperties qp[8];
    pGetQF(phys, &qc, qp);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qc; ++i) {
        if (qp[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qf = i; break; }
    }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo dqci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio };
    VkPhysicalDeviceFeatures req_feats = { .textureCompressionBC = VK_TRUE };
    PFN_vkGetDeviceProcAddr drv_gdpa = (PFN_vkGetDeviceProcAddr)drv_gipa(inst, "vkGetDeviceProcAddr");
    VkLayerDeviceLink dlink = { .pNext = NULL, .pfnNextGetInstanceProcAddr = drv_gipa, .pfnNextGetDeviceProcAddr = drv_gdpa };
    VkLayerDeviceCreateInfo ldci = { .sType = VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO, .function = VK_LAYER_LINK_INFO, .u.pLayerInfo = &dlink };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &ldci,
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

    /* ---- 1. BC1_RGBA (4-color + 3-color punch-through alpha) ---- */
    {
        /* 4-color: c0=0xF800 (red), c1=0x001F (blue), indices 0,1,2,3 ... */
        uint32_t blk1[2] = { (0x001Fu << 16) | 0xF800u, 0xE4E4E4E4u };
        uint8_t px[16 * 4];
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 4, 4, 1, 0, blk1, 8, px, sizeof(px)));
        bool ok4 = (px[0]==255 && px[1]==0 && px[2]==0 && px[3]==255) &&
                   (px[4]==0 && px[5]==0 && px[6]==255 && px[7]==255) &&
                   close_u8(px[8], 170, 1) && close_u8(px[10], 85, 1) &&
                   close_u8(px[12], 85, 1) && close_u8(px[14], 170, 1);
        /* 3-color punch-through: c0=0x001F <= c1=0xF800, index 3 = transparent (0,0,0,0) */
        uint32_t blk2[2] = { (0xF800u << 16) | 0x001Fu, 0xE4E4E4E4u };
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 4, 4, 1, 0, blk2, 8, px, sizeof(px)));
        bool ok3 = (px[0]==0 && px[2]==255 && px[3]==255) &&
                   (px[4]==255 && px[6]==0 && px[7]==255) &&
                   close_u8(px[8], 128, 1) && close_u8(px[10], 128, 1) && px[11]==255 &&
                   (px[12]==0 && px[13]==0 && px[14]==0 && px[15]==0);
        printf("[BC1_RGBA]    4-color=%s 3-color-punch=%s -> %s\n", ok4?"OK":"ERR", ok3?"OK":"ERR", (ok4&&ok3)?"PASS":"FAIL");
        if (!(ok4 && ok3)) failures++;
    }

    /* ---- 2. BC2 (4-bit explicit alpha + BC1 color) ---- */
    {
        uint32_t blk[4] = { 0xF840F840u, 0xF840F840u, (0x07E0u << 16) | 0xF800u, 0xE4E4E4E4u };
        uint8_t px[16 * 4];
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC2_UNORM_BLOCK, 4, 4, 1, 0, blk, 16, px, sizeof(px)));
        bool ok = (px[0]==255 && px[1]==0 && px[3]==0x00) &&
                  (px[4]==0 && px[5]==255 && px[7]==0x44) &&
                  close_u8(px[8], 170, 1) && close_u8(px[9], 85, 1) && px[11]==0x88 &&
                  close_u8(px[12], 85, 1) && close_u8(px[13], 170, 1) && px[15]==0xFF;
        printf("[BC2_UNORM]   alphas=(%u,%u,%u,%u) -> %s\n", px[3], px[7], px[11], px[15], ok?"PASS":"FAIL");
        if (!ok) failures++;
    }

    /* ---- 3. BC3 (8-alpha interpolated + BC1 color) ---- */
    {
        /* a0=210, a1=70 (a0 > a1 => 8-alpha mode). codes for px 0..3: 0, 1, 2, 3 */
        uint32_t a_bits = (0u) | (1u << 3) | (2u << 6) | (3u << 9);
        uint32_t blk[4] = { (a_bits << 16) | (70u << 8) | 210u, 0u, (0x001Fu << 16) | 0xF800u, 0xE4E4E4E4u };
        uint8_t px[16 * 4];
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC3_UNORM_BLOCK, 4, 4, 1, 0, blk, 16, px, sizeof(px)));
        /* Expected alphas: 210, 70, (6*210+70)/7=190, (5*210+2*70)/7=170 */
        bool ok = (px[3]==210 && px[7]==70 && close_u8(px[11], 190, 1) && close_u8(px[15], 170, 1) &&
                   px[0]==255 && px[6]==255);
        printf("[BC3_UNORM]   alphas=(%u,%u,%u,%u) [exp 210,70,190,170] -> %s\n",
               px[3], px[7], px[11], px[15], ok?"PASS":"FAIL");
        if (!ok) failures++;
    }

    /* ---- 4. BC4_UNORM & BC4_SNORM ---- */
    {
        uint32_t codes = (0u) | (1u << 3) | (2u << 6) | (7u << 9);
        uint32_t ublk[2] = { (codes << 16) | (200u << 8) | 100u, 0u }; /* e0=100 <= e1=200 => 6-val mode: 100, 200, 120, 255 */
        uint8_t upx[16];
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC4_UNORM_BLOCK, 4, 4, 1, 0, ublk, 8, upx, sizeof(upx)));
        bool ok_u = (upx[0]==100 && upx[1]==200 && close_u8(upx[2], 120, 1) && upx[3]==255);

        /* SNORM: e0=+70, e1=-70 (e0 > e1 => 8-val mode): 70, -70, +50, -50 (code 7 -> -50) */
        uint32_t sblk[2] = { (codes << 16) | ((uint32_t)(uint8_t)(-70) << 8) | (uint32_t)(uint8_t)(70), 0u };
        int8_t spx[16];
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC4_SNORM_BLOCK, 4, 4, 1, 0, sblk, 8, spx, sizeof(spx)));
        bool ok_s = (spx[0]==70 && spx[1]==-70 && abs(spx[2] - 50) <= 1 && abs(spx[3] - (-50)) <= 1);
        printf("[BC4_UNORM]   vals=(%u,%u,%u,%u) [exp 100,200,120,255] -> %s\n",
               upx[0], upx[1], upx[2], upx[3], ok_u?"PASS":"FAIL");
        printf("[BC4_SNORM]   vals=(%d,%d,%d,%d) [exp 70,-70,50,-50] -> %s\n",
               spx[0], spx[1], spx[2], spx[3], ok_s?"PASS":"FAIL");
        if (!ok_u) failures++;
        if (!ok_s) failures++;
    }

    /* ---- 5. BC5_UNORM & BC5_SNORM ---- */
    {
        uint32_t codes = (0u) | (1u << 3) | (2u << 6) | (3u << 9);
        uint32_t ublk[4] = {
            (codes << 16) | (70u << 8) | 210u, 0u,
            (codes << 16) | (200u << 8) | 100u, 0u,
        };
        uint8_t upx[16 * 2];
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC5_UNORM_BLOCK, 4, 4, 1, 0, ublk, 16, upx, sizeof(upx)));
        bool ok_u = (upx[0]==210 && upx[1]==100 && upx[2]==70 && upx[3]==200 &&
                     close_u8(upx[4], 190, 1) && close_u8(upx[5], 120, 1));

        uint32_t sblk[4] = {
            (codes << 16) | ((uint32_t)(uint8_t)(-70) << 8) | 70u, 0u,
            (codes << 16) | (100u << 8) | (uint32_t)(uint8_t)(-100), 0u,
        };
        int8_t spx[16 * 2];
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC5_SNORM_BLOCK, 4, 4, 1, 0, sblk, 16, spx, sizeof(spx)));
        bool ok_s = (spx[0]==70 && spx[1]==-100 && spx[2]==-70 && spx[3]==100 &&
                     abs(spx[4]-50)<=1 && abs(spx[5]-(-60))<=1);
        printf("[BC5_UNORM]   rg[0..2]=(%u,%u)(%u,%u)(%u,%u) -> %s\n",
               upx[0],upx[1],upx[2],upx[3],upx[4],upx[5], ok_u?"PASS":"FAIL");
        printf("[BC5_SNORM]   rg[0..2]=(%d,%d)(%d,%d)(%d,%d) -> %s\n",
               spx[0],spx[1],spx[2],spx[3],spx[4],spx[5], ok_s?"PASS":"FAIL");
        if (!ok_u) failures++;
        if (!ok_s) failures++;
    }

    /* ---- 6. BC6H_UFLOAT & BC6H_SFLOAT (Mode 10: 1-subset 10.10 untransformed) ---- */
    {
        /* Mode 10 (m5 = 3): e0 = (512, 0, 256), e1 = (1023, 512, 0). tid=0 gets idx=0 (e0), tid=1 gets idx=15 (e1), tid=2 gets idx=7 (~mid) */
        BitWriter bw; bw_init(&bw);
        bw_put(&bw, 3u, 5);      /* mode 10 */
        bw_put(&bw, 512u, 10);   /* e0.r */
        bw_put(&bw, 0u, 10);     /* e0.g */
        bw_put(&bw, 256u, 10);   /* e0.b */
        bw_put(&bw, 1023u, 10);  /* e1.r */
        bw_put(&bw, 512u, 10);   /* e1.g */
        bw_put(&bw, 0u, 10);     /* e1.b */
        bw_put(&bw, 0u, 3);      /* tid 0 (anchor, 3 bits) -> 0 */
        bw_put(&bw, 15u, 4);     /* tid 1 -> 15 */
        bw_put(&bw, 7u, 4);      /* tid 2 -> 7 (weight 30/64) */

        uint16_t f16[16 * 4];
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC6H_UFLOAT_BLOCK, 4, 4, 1, 0, bw.w, 16, f16, sizeof(f16)));
        /* Reference for ufloat 10-bit: unq(512)=0x8020 -> h=(0x8020*31)>>6 = 0x3E0F -> ~1.515; unq(1023)=0xFFFF -> h=0x7BFF -> 65504.0 */
        float r0 = f16_to_f32(f16[0]), g0 = f16_to_f32(f16[1]), b0 = f16_to_f32(f16[2]), a0 = f16_to_f32(f16[3]);
        float r1 = f16_to_f32(f16[4]), g1 = f16_to_f32(f16[5]);
        float exp_r0 = f16_to_f32((uint16_t)((((512 << 16) + 0x8000) >> 10) * 31 >> 6));
        float exp_r1 = f16_to_f32((uint16_t)((0xFFFF * 31) >> 6));
        bool ok_u = (fabsf(r0 - exp_r0) < 1e-2f && fabsf(g0) < 1e-5f && fabsf(a0 - 1.0f) < 1e-4f &&
                     fabsf(r1 - exp_r1) / exp_r1 < 1e-3f && fabsf(g1 - exp_r0) < 1e-2f && b0 > 0.0f);

        /* SFLOAT: e0.r = -256 (0x300 in 10-bit signed), e1.r = +256 */
        bw_init(&bw);
        bw_put(&bw, 3u, 5);
        bw_put(&bw, (uint32_t)(-256) & 0x3FFu, 10);
        bw_put(&bw, 0u, 10);
        bw_put(&bw, 0u, 10);
        bw_put(&bw, 256u, 10);
        bw_put(&bw, 0u, 10);
        bw_put(&bw, 0u, 10);
        bw_put(&bw, 0u, 3);
        bw_put(&bw, 15u, 4);
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC6H_SFLOAT_BLOCK, 4, 4, 1, 0, bw.w, 16, f16, sizeof(f16)));
        float sr0 = f16_to_f32(f16[0]), sr1 = f16_to_f32(f16[4]);
        bool ok_s = (sr0 < -0.5f && sr1 > 0.5f && fabsf(sr0 + sr1) < 1e-2f);
        printf("[BC6H_UFLOAT] px0=(%.3f,%.3f,%.3f) px1.r=%.1f -> %s\n", r0, g0, b0, r1, ok_u?"PASS":"FAIL");
        printf("[BC6H_SFLOAT] px0.r=%.3f px1.r=%.3f -> %s\n", sr0, sr1, ok_s?"PASS":"FAIL");
        if (!ok_u) failures++;
        if (!ok_s) failures++;
    }

    /* ---- 7. BC7 Modes 0, 1, 4, 6, 7 + SRGB + Mipmap Level 1 ---- */
    {
        uint8_t px[16 * 4];
        BitWriter bw;

        /* BC7 Mode 6 (1-subset, 7777 RGBA, 2 ep p-bits, 4-bit indices) */
        bw_init(&bw);
        bw_put(&bw, 1u << 6, 7); /* mode 6 */
        bw_put(&bw, 127u, 7); bw_put(&bw, 0u, 7);   /* R0=127, R1=0 */
        bw_put(&bw, 0u, 7);   bw_put(&bw, 127u, 7); /* G0=0, G1=127 */
        bw_put(&bw, 64u, 7);  bw_put(&bw, 64u, 7);  /* B0=64, B1=64 */
        bw_put(&bw, 127u, 7); bw_put(&bw, 64u, 7);  /* A0=127, A1=64 */
        bw_put(&bw, 1u, 1);   bw_put(&bw, 0u, 1);   /* p0=1, p1=0 => R0=255,R1=0, G0=1,G1=254, B0=129,B1=128, A0=255,A1=128 */
        bw_put(&bw, 0u, 3);   /* tid 0 (anchor): idx 0 -> (255, 1, 129, 255) */
        bw_put(&bw, 15u, 4);  /* tid 1: idx 15 -> (0, 254, 128, 128) */
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC7_UNORM_BLOCK, 4, 4, 1, 0, bw.w, 16, px, sizeof(px)));
        bool ok_m6 = (px[0]==255 && px[1]==1 && px[2]==129 && px[3]==255 &&
                      px[4]==0 && px[5]==254 && px[6]==128 && px[7]==128);

        /* BC7 Mode 6 on VK_FORMAT_BC7_SRGB_BLOCK (SRGB backing + UNORM storage decode) */
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC7_SRGB_BLOCK, 4, 4, 1, 0, bw.w, 16, px, sizeof(px)));
        bool ok_srgb = (px[0]==255 && px[1]==1 && px[2]==129 && px[3]==255 &&
                        px[4]==0 && px[5]==254 && px[6]==128 && px[7]==128);

        /* BC7 Mode 6 on Mipmap Level 1 (8x8 image with 2 mips, upload & readback mip 1 = 4x4) */
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC7_UNORM_BLOCK, 8, 8, 2, 1, bw.w, 16, px, sizeof(px)));
        bool ok_mip1 = (px[0]==255 && px[1]==1 && px[2]==129 && px[3]==255 &&
                        px[4]==0 && px[5]==254 && px[6]==128 && px[7]==128);

        /* BC7 Mode 0 (3-subset, part=0, 4-bit RGB, 6 ep p-bits, 3-bit indices) */
        bw_init(&bw);
        bw_put(&bw, 1u << 0, 1); /* mode 0 */
        bw_put(&bw, 0u, 4);      /* part 0: tid 0 -> sub 0, tid 2 -> sub 1, tid 15 -> sub 2 */
        /* R[0..5] = 15,0, 0,15, 8,8 */
        bw_put(&bw, 15u, 4); bw_put(&bw, 0u, 4); bw_put(&bw, 0u, 4); bw_put(&bw, 15u, 4); bw_put(&bw, 8u, 4); bw_put(&bw, 8u, 4);
        /* G[0..5] = 0,0, 15,15, 0,0 */
        bw_put(&bw, 0u, 4);  bw_put(&bw, 0u, 4); bw_put(&bw, 15u, 4); bw_put(&bw, 15u, 4); bw_put(&bw, 0u, 4); bw_put(&bw, 0u, 4);
        /* B[0..5] = 0,0, 0,0, 15,15 */
        bw_put(&bw, 0u, 4);  bw_put(&bw, 0u, 4); bw_put(&bw, 0u, 4); bw_put(&bw, 0u, 4); bw_put(&bw, 15u, 4); bw_put(&bw, 15u, 4);
        /* 6 p-bits all 1 => sub0 ep0=(255,8,8), sub1 ep0=(8,255,8), sub2 ep0=(140,8,255) */
        bw_put(&bw, 0x3Fu, 6);
        /* All indices 0 */
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC7_UNORM_BLOCK, 4, 4, 1, 0, bw.w, 16, px, sizeof(px)));
        uint32_t e15 = expand8_ref((15u << 1) | 1u, 5);
        uint32_t e0  = expand8_ref(1u, 5);
        uint32_t e8  = expand8_ref((8u << 1) | 1u, 5);
        bool ok_m0 = (px[0]==e15 && px[1]==e0 && px[2]==e0 && px[3]==255 &&
                      px[8]==e0 && px[9]==e15 && px[10]==e0 &&
                      px[60]==e8 && px[61]==e0 && px[62]==e15);

        /* BC7 Mode 1 (2-subset, part=0 [cols 0-1=sub0, cols 2-3=sub1], 6-bit RGB, 2 shared p-bits, 3-bit indices) */
        bw_init(&bw);
        bw_put(&bw, 1u << 1, 2); /* mode 1 */
        bw_put(&bw, 0u, 6);      /* part 0 */
        bw_put(&bw, 63u, 6); bw_put(&bw, 63u, 6); bw_put(&bw, 0u, 6);  bw_put(&bw, 0u, 6);  /* R */
        bw_put(&bw, 0u, 6);  bw_put(&bw, 0u, 6);  bw_put(&bw, 63u, 6); bw_put(&bw, 63u, 6); /* G */
        bw_put(&bw, 0u, 6);  bw_put(&bw, 0u, 6);  bw_put(&bw, 0u, 6);  bw_put(&bw, 0u, 6);  /* B */
        bw_put(&bw, 1u, 1);  bw_put(&bw, 1u, 1);  /* shared p-bits = 1 */
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC7_UNORM_BLOCK, 4, 4, 1, 0, bw.w, 16, px, sizeof(px)));
        uint32_t m1_hi = expand8_ref((63u << 1) | 1u, 7);
        uint32_t m1_lo = expand8_ref(1u, 7);
        bool ok_m1 = (px[0]==m1_hi && px[1]==m1_lo && px[8]==m1_lo && px[9]==m1_hi && px[3]==255);

        /* BC7 Mode 4 (1-subset, rot=1 [swap R<->A], isel=0, 5-bit RGB, 6-bit A, 2-bit idx1, 3-bit idx2) */
        bw_init(&bw);
        bw_put(&bw, 1u << 4, 5); /* mode 4 */
        bw_put(&bw, 1u, 2);      /* rot = 1 (swap R and A) */
        bw_put(&bw, 0u, 1);      /* isel = 0 */
        bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);   /* R0=0, R1=0 (becomes A) */
        bw_put(&bw, 31u, 5); bw_put(&bw, 31u, 5);  /* G0=255, G1=255 */
        bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);   /* B0=0, B1=0 */
        bw_put(&bw, 63u, 6); bw_put(&bw, 63u, 6);  /* A0=255, A1=255 (becomes R) */
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC7_UNORM_BLOCK, 4, 4, 1, 0, bw.w, 16, px, sizeof(px)));
        bool ok_m4 = (px[0]==255 && px[1]==255 && px[2]==0 && px[3]==0);

        /* BC7 Mode 7 (2-subset, part=0, 5555 RGBA, 4 ep p-bits, 2-bit indices) */
        bw_init(&bw);
        bw_put(&bw, 1u << 7, 8); /* mode 7 */
        bw_put(&bw, 0u, 6);      /* part 0 */
        bw_put(&bw, 31u, 5); bw_put(&bw, 31u, 5); bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);  /* R */
        bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);  bw_put(&bw, 31u, 5); bw_put(&bw, 31u, 5); /* G */
        bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);  bw_put(&bw, 0u, 5);  /* B */
        bw_put(&bw, 31u, 5); bw_put(&bw, 31u, 5); bw_put(&bw, 16u, 5); bw_put(&bw, 16u, 5); /* A */
        bw_put(&bw, 0xFu, 4);    /* 4 p-bits all 1 */
        CHECK_VK(run_bcn_upload_readback(&c, VK_FORMAT_BC7_UNORM_BLOCK, 4, 4, 1, 0, bw.w, 16, px, sizeof(px)));
        uint32_t m7_hi = expand8_ref((31u << 1) | 1u, 6);
        uint32_t m7_lo = expand8_ref(1u, 6);
        uint32_t m7_mid = expand8_ref((16u << 1) | 1u, 6);
        bool ok_m7 = (px[0]==m7_hi && px[1]==m7_lo && px[3]==m7_hi &&
                      px[8]==m7_lo && px[9]==m7_hi && px[11]==m7_mid);

        printf("[BC7_MODES]   M0=%s M1=%s M4=%s M6=%s M7=%s -> %s\n",
               ok_m0?"OK":"ERR", ok_m1?"OK":"ERR", ok_m4?"OK":"ERR", ok_m6?"OK":"ERR", ok_m7?"OK":"ERR",
               (ok_m0&&ok_m1&&ok_m4&&ok_m6&&ok_m7)?"PASS":"FAIL");
        printf("[BC7_SRGB]    px0=(%u,%u,%u,%u) -> %s\n", px[0], px[1], px[2], px[3], ok_srgb?"PASS":"FAIL");
        printf("[BC7_MIP1]    8x8 mip1 4x4 decode -> %s\n", ok_mip1?"PASS":"FAIL");
        if (!(ok_m0 && ok_m1 && ok_m4 && ok_m6 && ok_m7)) failures++;
        if (!ok_srgb) failures++;
        if (!ok_mip1) failures++;
    }

    pDestroyCP(dev, c.cpool, NULL);
    pDestroyDev(dev, NULL);
    pDestroyInst(inst, NULL);
    dlclose(layer);
    dlclose(vklib);

    printf("OVERALL BC1-BC7 E2E RESULT: %s (failures=%d)\n", failures == 0 ? "ALL PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
