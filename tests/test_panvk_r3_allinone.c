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
#include <hardware/hwvulkan.h>

#define CHECK_VK(call) do { \
    VkResult _r = (call); \
    if (_r != VK_SUCCESS) { \
        fprintf(stderr, "VK ERROR %d at line %d (%s)\n", (int)_r, __LINE__, #call); \
        return 1; \
    } \
} while (0)

typedef struct { uint32_t w[4]; uint32_t pos; } BitWriter;
static void bw_init(BitWriter *bw) { memset(bw, 0, sizeof(*bw)); }
static void bw_put(BitWriter *bw, uint32_t val, uint32_t bits) {
    for (uint32_t i = 0; i < bits; ++i) {
        if ((val >> i) & 1u) bw->w[bw->pos >> 5] |= (1u << (bw->pos & 31u));
        bw->pos++;
    }
}

static float f16_to_f32(uint16_t h) {
    uint32_t sign = (uint32_t)(h >> 15) << 31;
    uint32_t exp = (h >> 10) & 0x1F, mant = h & 0x3FF, f;
    if (exp == 0) {
        if (mant == 0) f = sign;
        else { exp = 127 - 14; while ((mant & 0x400) == 0) { mant <<= 1; exp--; } mant &= 0x3FF; f = sign | (exp << 23) | (mant << 13); }
    } else if (exp == 31) f = sign | 0x7F800000u | (mant << 13);
    else f = sign | ((exp + 112) << 23) | (mant << 13);
    float out; memcpy(&out, &f, 4); return out;
}

static uint32_t expand8_ref(uint32_t v, uint32_t bits) {
    return (bits >= 8u) ? (v & 0xFFu) : (((v << (8u - bits)) | (v >> (2u * bits - 8u))) & 0xFFu);
}

static bool close_u8(uint8_t a, uint8_t b, int tol) {
    int d = (int)a - (int)b; return d >= -tol && d <= tol;
}

typedef struct {
    VkDevice dev; VkQueue queue; VkCommandPool cpool;
    VkPhysicalDeviceMemoryProperties mp;
    PFN_vkCreateBuffer CreateBuffer; PFN_vkDestroyBuffer DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements; PFN_vkBindBufferMemory BindBufferMemory;
    PFN_vkCreateImage CreateImage; PFN_vkDestroyImage DestroyImage;
    PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements; PFN_vkBindImageMemory BindImageMemory;
    PFN_vkAllocateMemory AllocateMemory; PFN_vkFreeMemory FreeMemory;
    PFN_vkMapMemory MapMemory; PFN_vkUnmapMemory UnmapMemory;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers; PFN_vkFreeCommandBuffers FreeCommandBuffers;
    PFN_vkBeginCommandBuffer BeginCommandBuffer; PFN_vkEndCommandBuffer EndCommandBuffer;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
    PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage; PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer;
    PFN_vkQueueSubmit QueueSubmit; PFN_vkQueueWaitIdle QueueWaitIdle;
} Ctx;

static uint32_t find_mem(const Ctx *c, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < c->mp.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && ((c->mp.memoryTypes[i].propertyFlags & req) == req)) return i;
    return UINT32_MAX;
}

static int run_bcn(Ctx *c, VkFormat fmt, const void *src, size_t sbytes, void *dst, size_t dbytes) {
    VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VkBuffer sbuf, dbuf; VkDeviceMemory smem, dmem, imem; VkImage img;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = sbytes, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    CHECK_VK(c->CreateBuffer(c->dev, &bci, NULL, &sbuf));
    VkMemoryRequirements mr; c->GetBufferMemoryRequirements(c->dev, sbuf, &mr);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = find_mem(c, mr.memoryTypeBits, host) };
    CHECK_VK(c->AllocateMemory(c->dev, &mai, NULL, &smem));
    CHECK_VK(c->BindBufferMemory(c->dev, sbuf, smem, 0));
    void *p = NULL; CHECK_VK(c->MapMemory(c->dev, smem, 0, sbytes, 0, &p)); memcpy(p, src, sbytes); c->UnmapMemory(c->dev, smem);

    bci.size = dbytes; bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    CHECK_VK(c->CreateBuffer(c->dev, &bci, NULL, &dbuf));
    c->GetBufferMemoryRequirements(c->dev, dbuf, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(c, mr.memoryTypeBits, host);
    CHECK_VK(c->AllocateMemory(c->dev, &mai, NULL, &dmem));
    CHECK_VK(c->BindBufferMemory(c->dev, dbuf, dmem, 0));

    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = fmt,
        .extent = { 4, 4, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    CHECK_VK(c->CreateImage(c->dev, &ici, NULL, &img));
    c->GetImageMemoryRequirements(c->dev, img, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = find_mem(c, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    CHECK_VK(c->AllocateMemory(c->dev, &mai, NULL, &imem));
    CHECK_VK(c->BindImageMemory(c->dev, img, imem, 0));

    VkCommandBuffer cmd;
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = c->cpool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    CHECK_VK(c->AllocateCommandBuffers(c->dev, &cbai, &cmd));
    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK_VK(c->BeginCommandBuffer(cmd, &cbbi));

    VkImageMemoryBarrier bar = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
    };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &bar);
    VkBufferImageCopy reg = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 4, 4, 1 } };
    c->CmdCopyBufferToImage(cmd, sbuf, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    bar.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; bar.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    bar.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; bar.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &bar);
    c->CmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dbuf, 1, &reg);
    CHECK_VK(c->EndCommandBuffer(cmd));

    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    CHECK_VK(c->QueueSubmit(c->queue, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(c->QueueWaitIdle(c->queue));

    CHECK_VK(c->MapMemory(c->dev, dmem, 0, dbytes, 0, &p)); memcpy(dst, p, dbytes); c->UnmapMemory(c->dev, dmem);
    c->FreeCommandBuffers(c->dev, c->cpool, 1, &cmd);
    c->DestroyImage(c->dev, img, NULL); c->FreeMemory(c->dev, imem, NULL);
    c->DestroyBuffer(c->dev, sbuf, NULL); c->FreeMemory(c->dev, smem, NULL);
    c->DestroyBuffer(c->dev, dbuf, NULL); c->FreeMemory(c->dev, dmem, NULL);
    return 0;
}

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] :
        "/data/local/tmp/mali_release/panvk_mali_kbase_v9/vulkan.panvk_kbase.so";
    int probe_only = (argc > 2 && strcmp(argv[2], "--probe-only") == 0);

    dlopen("/system/lib64/libnativewindow.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/liblog.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/libsync.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/libhardware.so", RTLD_NOW | RTLD_GLOBAL);
    dlopen("/system/lib64/libz.so", RTLD_NOW | RTLD_GLOBAL);

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }
    hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
    hw_device_t *hwdev = NULL;
    if (!hmi || hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, &hwdev) != 0 || !hwdev) {
        fprintf(stderr, "HMI open failed\n"); return 1;
    }
    hwvulkan_device_t *vkdev = (hwvulkan_device_t *)hwdev;
    PFN_vkGetInstanceProcAddr gipa = vkdev->GetInstanceProcAddr;

    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "r3_allinone", .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(vkdev->CreateInstance(&ici, NULL, &inst));

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties pProps = (PFN_vkGetPhysicalDeviceProperties)gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceFeatures pFeats = (PFN_vkGetPhysicalDeviceFeatures)gipa(inst, "vkGetPhysicalDeviceFeatures");
    PFN_vkGetPhysicalDeviceQueueFamilyProperties pQF = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)gipa(inst, "vkGetPhysicalDeviceQueueFamilyProperties");
    PFN_vkGetPhysicalDeviceMemoryProperties pMP = (PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkCreateDevice pCreateDev = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkDestroyInstance pDestroyInst = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");

    uint32_t nd = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(pEnum(inst, &nd, &phys));
    VkPhysicalDeviceProperties props; pProps(phys, &props);
    VkPhysicalDeviceFeatures feats; pFeats(phys, &feats);

    const char *env_bcn = getenv("PANVK_BCN");
    printf("All-In-One Driver: %s (API %u.%u.%u) | PANVK_BCN=%s | textureCompressionBC=%s\n",
           props.deviceName, VK_API_VERSION_MAJOR(props.apiVersion),
           VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion),
           env_bcn ? env_bcn : "(default=1)", feats.textureCompressionBC ? "TRUE" : "FALSE");

    if (probe_only) {
        pDestroyInst(inst, NULL); hwdev->close(hwdev); dlclose(lib);
        return 0;
    }
    if (!feats.textureCompressionBC) { fprintf(stderr, "Expected textureCompressionBC=TRUE!\n"); return 1; }

    uint32_t qc = 8; VkQueueFamilyProperties qp[8]; pQF(phys, &qc, qp);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qc; ++i) if (qp[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qf = i; break; }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo dqci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio };
    VkPhysicalDeviceFeatures req = { .textureCompressionBC = VK_TRUE };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci, .pEnabledFeatures = &req };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK_VK(pCreateDev(phys, &dci, NULL, &dev));

    Ctx c = { .dev = dev }; pMP(phys, &c.mp);
#define LD(n) c.n = (PFN_vk##n)gdpa(dev, "vk" #n)
    LD(CreateBuffer); LD(DestroyBuffer); LD(GetBufferMemoryRequirements); LD(BindBufferMemory);
    LD(CreateImage); LD(DestroyImage); LD(GetImageMemoryRequirements); LD(BindImageMemory);
    LD(AllocateMemory); LD(FreeMemory); LD(MapMemory); LD(UnmapMemory);
    LD(AllocateCommandBuffers); LD(FreeCommandBuffers); LD(BeginCommandBuffer); LD(EndCommandBuffer);
    LD(CmdPipelineBarrier); LD(CmdCopyBufferToImage); LD(CmdCopyImageToBuffer);
    LD(QueueSubmit); LD(QueueWaitIdle);
#undef LD
    PFN_vkGetDeviceQueue pGetQ = (PFN_vkGetDeviceQueue)gdpa(dev, "vkGetDeviceQueue");
    PFN_vkCreateCommandPool pCreateCP = (PFN_vkCreateCommandPool)gdpa(dev, "vkCreateCommandPool");
    PFN_vkDestroyCommandPool pDestroyCP = (PFN_vkDestroyCommandPool)gdpa(dev, "vkDestroyCommandPool");
    PFN_vkDestroyDevice pDestroyDev = (PFN_vkDestroyDevice)gdpa(dev, "vkDestroyDevice");

    pGetQ(dev, qf, 0, &c.queue);
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qf };
    CHECK_VK(pCreateCP(dev, &cpci, NULL, &c.cpool));

    int fails = 0;
    { /* BC1 */
        uint32_t blk[2] = { (0x001Fu << 16) | 0xF800u, 0xE4E4E4E4u }; uint8_t px[64];
        CHECK_VK(run_bcn(&c, VK_FORMAT_BC1_RGBA_UNORM_BLOCK, blk, 8, px, 64));
        bool ok = (px[0]==255 && px[2]==0 && px[3]==255 && px[4]==0 && px[6]==255 && close_u8(px[8],170,1) && close_u8(px[10],85,1));
        printf("[R3 Built-in BC1]  px0=(%u,%u,%u,%u) px2=(%u,%u,%u,%u) -> %s\n", px[0],px[1],px[2],px[3],px[8],px[9],px[10],px[11], ok?"PASS":"FAIL");
        if (!ok) fails++;
    }
    { /* BC3 */
        uint32_t ab = 0u | (1u<<3) | (2u<<6) | (3u<<9);
        uint32_t blk[4] = { (ab<<16)|(70u<<8)|210u, 0u, (0x001Fu<<16)|0xF800u, 0xE4E4E4E4u }; uint8_t px[64];
        CHECK_VK(run_bcn(&c, VK_FORMAT_BC3_UNORM_BLOCK, blk, 16, px, 64));
        bool ok = (px[3]==210 && px[7]==70 && close_u8(px[11],190,1) && close_u8(px[15],170,1));
        printf("[R3 Built-in BC3]  alphas=(%u,%u,%u,%u) -> %s\n", px[3],px[7],px[11],px[15], ok?"PASS":"FAIL");
        if (!ok) fails++;
    }
    { /* BC5 */
        uint32_t cd = 0u | (1u<<3) | (2u<<6) | (3u<<9);
        uint32_t blk[4] = { (cd<<16)|(70u<<8)|210u, 0u, (cd<<16)|(200u<<8)|100u, 0u }; uint8_t px[32];
        CHECK_VK(run_bcn(&c, VK_FORMAT_BC5_UNORM_BLOCK, blk, 16, px, 32));
        bool ok = (px[0]==210 && px[1]==100 && px[2]==70 && px[3]==200 && close_u8(px[4],190,1) && close_u8(px[5],120,1));
        printf("[R3 Built-in BC5]  rg[0..2]=(%u,%u)(%u,%u)(%u,%u) -> %s\n", px[0],px[1],px[2],px[3],px[4],px[5], ok?"PASS":"FAIL");
        if (!ok) fails++;
    }
    { /* BC6H */
        BitWriter bw; bw_init(&bw);
        bw_put(&bw,3u,5); bw_put(&bw,512u,10); bw_put(&bw,0u,10); bw_put(&bw,256u,10);
        bw_put(&bw,1023u,10); bw_put(&bw,512u,10); bw_put(&bw,0u,10); bw_put(&bw,0u,3); bw_put(&bw,15u,4);
        uint16_t f16[64];
        CHECK_VK(run_bcn(&c, VK_FORMAT_BC6H_UFLOAT_BLOCK, bw.w, 16, f16, 128));
        float r0 = f16_to_f32(f16[0]), r1 = f16_to_f32(f16[4]);
        bool ok = (fabsf(r0 - 1.515f) < 0.02f && fabsf(r1 - 65504.0f) < 100.0f);
        printf("[R3 Built-in BC6H] px0.r=%.3f px1.r=%.1f -> %s\n", r0, r1, ok?"PASS":"FAIL");
        if (!ok) fails++;
    }
    { /* BC7 M6 & M7 */
        uint8_t px[64]; BitWriter bw;
        bw_init(&bw); bw_put(&bw,1u<<6,7);
        bw_put(&bw,127u,7); bw_put(&bw,0u,7); bw_put(&bw,0u,7); bw_put(&bw,127u,7);
        bw_put(&bw,64u,7); bw_put(&bw,64u,7); bw_put(&bw,127u,7); bw_put(&bw,64u,7);
        bw_put(&bw,1u,1); bw_put(&bw,0u,1); bw_put(&bw,0u,3); bw_put(&bw,15u,4);
        CHECK_VK(run_bcn(&c, VK_FORMAT_BC7_UNORM_BLOCK, bw.w, 16, px, 64));
        bool ok6 = (px[0]==255 && px[1]==1 && px[2]==129 && px[3]==255 && px[4]==0 && px[5]==254 && px[6]==128 && px[7]==128);

        bw_init(&bw); bw_put(&bw,1u<<7,8); bw_put(&bw,0u,6);
        bw_put(&bw,31u,5); bw_put(&bw,31u,5); bw_put(&bw,0u,5); bw_put(&bw,0u,5);
        bw_put(&bw,0u,5); bw_put(&bw,0u,5); bw_put(&bw,31u,5); bw_put(&bw,31u,5);
        bw_put(&bw,0u,5); bw_put(&bw,0u,5); bw_put(&bw,0u,5); bw_put(&bw,0u,5);
        bw_put(&bw,31u,5); bw_put(&bw,31u,5); bw_put(&bw,16u,5); bw_put(&bw,16u,5); bw_put(&bw,0xFu,4);
        CHECK_VK(run_bcn(&c, VK_FORMAT_BC7_UNORM_BLOCK, bw.w, 16, px, 64));
        uint32_t hi=expand8_ref((31u<<1)|1u,6), lo=expand8_ref(1u,6), mid=expand8_ref((16u<<1)|1u,6);
        bool ok7 = (px[0]==hi && px[1]==lo && px[3]==hi && px[8]==lo && px[9]==hi && px[11]==mid);
        printf("[R3 Built-in BC7]  M6=%s M7=%s -> %s\n", ok6?"OK":"ERR", ok7?"OK":"ERR", (ok6&&ok7)?"PASS":"FAIL");
        if (!(ok6 && ok7)) fails++;
    }

    pDestroyCP(dev, c.cpool, NULL); pDestroyDev(dev, NULL); pDestroyInst(inst, NULL);
    hwdev->close(hwdev); dlclose(lib);
    printf("R3 ALL-IN-ONE BCn RESULT: %s (failures=%d)\n", fails == 0 ? "ALL PASS" : "FAIL", fails);
    return fails == 0 ? 0 : 1;
}
