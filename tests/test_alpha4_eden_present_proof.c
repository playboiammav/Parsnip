/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Headless background live-render proof + 300-frame swapchain FPS benchmark
 * on real Android Gralloc AHardwareBuffer (NO Activity / NO audio / NO UI).
 *
 * Reproduces Eden's exact Android Swapchain & multi-pass 3D presentation path:
 *   1. Queries vkGetSwapchainGrallocUsage2ANDROID() from vulkan.panvk_kbase.so
 *   2. Allocates real Android AHardwareBuffer via AHardwareBuffer_allocate()
 *   3. Imports via VkNativeBufferANDROID (ANB swapchain path)
 *   4. Decodes a BC1 compressed texture via Parsnip's built-in GPU compute decoder
 *   5. Runs a 3-pass 3D frame:
 *      - Pass 1: Depth-only prepass (fs == NULL) into D32_SFLOAT
 *      - Pass 2: Indexed vertex-buffer draw sampling the BC1 texture via VkDescriptorSet
 *                into an offscreen VK_IMAGE_TILING_OPTIMAL RGBA8 render target
 *      - Pass 3: vkCmdBlitImage from offscreen optimal RT into the real Android AHardwareBuffer
 *      - Present: vkQueueSignalReleaseImageANDROID()
 *   6. Locks AHardwareBuffer from CPU, verifies non-black RGB pixels, saves
 *      parsnip_eden_present_proof.ppm (converted to /sdcard/Download/parsnip_live_render_proof.png),
 *      and runs a 300-frame timed swapchain loop reporting sustained FPS & ms/frame.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

typedef struct AHardwareBuffer AHardwareBuffer;
typedef struct native_handle {
    int version;
    int numFds;
    int numInts;
    int data[0];
} native_handle_t;

typedef struct AHardwareBuffer_Desc {
    uint32_t width;
    uint32_t height;
    uint32_t layers;
    uint32_t format;
    uint64_t usage;
    uint32_t stride;
    uint32_t rfu0;
    uint64_t rfu1;
} AHardwareBuffer_Desc;

typedef struct {
    VkStructureType sType;
    const void *pNext;
    const native_handle_t *handle;
    int stride;
    int format;
    int usage;
    struct { uint64_t consumer; uint64_t producer; } usage2;
} VkNativeBufferANDROID_local;

#define VK_STRUCTURE_TYPE_NATIVE_BUFFER_ANDROID_LOCAL ((VkStructureType)1000010000)

typedef int (*PFN_AHB_allocate)(const AHardwareBuffer_Desc *, AHardwareBuffer **);
typedef void (*PFN_AHB_release)(AHardwareBuffer *);
typedef void (*PFN_AHB_describe)(const AHardwareBuffer *, AHardwareBuffer_Desc *);
typedef const native_handle_t *(*PFN_AHB_getNativeHandle)(const AHardwareBuffer *);
typedef int (*PFN_AHB_lock)(AHardwareBuffer *, uint64_t, int32_t, const void *, void **);
typedef int (*PFN_AHB_unlock)(AHardwareBuffer *, int32_t *);

typedef VkResult (VKAPI_PTR *PFN_vkGetSwapchainGrallocUsage2ANDROID)(
    VkDevice, VkFormat, VkImageUsageFlags, uint32_t, uint64_t *, uint64_t *);
typedef VkResult (VKAPI_PTR *PFN_vkAcquireImageANDROID)(
    VkDevice, VkImage, int, VkSemaphore, VkFence);
typedef VkResult (VKAPI_PTR *PFN_vkQueueSignalReleaseImageANDROID)(
    VkQueue, uint32_t, const VkSemaphore *, VkImage, int *);

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

#include "alpha3_tex_vs_spv.h"
#include "alpha3_tex_fs_spv.h"
#include "test_a4_vs_tri.h"
#include "test_a4_fs_tex.h"

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *so_path = (argc > 1) ? argv[1]
        : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_v0.1.0-alpha.2.stripped.so";

    void *nw = dlopen("libnativewindow.so", RTLD_NOW);
    if (!nw) { fprintf(stderr, "dlopen libnativewindow.so failed\n"); return 1; }
    PFN_AHB_allocate ahb_alloc = (PFN_AHB_allocate)dlsym(nw, "AHardwareBuffer_allocate");
    PFN_AHB_release ahb_release = (PFN_AHB_release)dlsym(nw, "AHardwareBuffer_release");
    PFN_AHB_describe ahb_describe = (PFN_AHB_describe)dlsym(nw, "AHardwareBuffer_describe");
    PFN_AHB_getNativeHandle ahb_get_handle = (PFN_AHB_getNativeHandle)dlsym(nw, "AHardwareBuffer_getNativeHandle");
    PFN_AHB_lock ahb_lock = (PFN_AHB_lock)dlsym(nw, "AHardwareBuffer_lock");
    PFN_AHB_unlock ahb_unlock = (PFN_AHB_unlock)dlsym(nw, "AHardwareBuffer_unlock");

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen driver failed: %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCI(&ici, NULL, &inst) != VK_SUCCESS) return 2;

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties pProps = (PFN_vkGetPhysicalDeviceProperties)gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkCreateDevice pCD = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkDestroyInstance pDI = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");

    uint32_t np = 1; VkPhysicalDevice pd = VK_NULL_HANDLE;
    pEnum(inst, &np, &pd);
    VkPhysicalDeviceProperties props; pProps(pd, &props);
    printf("GPU: %s (API %u.%u.%u)\n", props.deviceName,
           VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion));

    float prio = 1.0f;
    const char *exts[] = { "VK_ANDROID_native_buffer" };
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = VK_TRUE };
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f13, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = exts };
    VkDevice dev = VK_NULL_HANDLE;
    if (pCD(pd, &dci, NULL, &dev) != VK_SUCCESS) return 3;

    PFN_vkGetDeviceQueue pGQ = (PFN_vkGetDeviceQueue)gdpa(dev, "vkGetDeviceQueue");
    PFN_vkGetSwapchainGrallocUsage2ANDROID pGU2 = (PFN_vkGetSwapchainGrallocUsage2ANDROID)gdpa(dev, "vkGetSwapchainGrallocUsage2ANDROID");
    PFN_vkAcquireImageANDROID pAcq = (PFN_vkAcquireImageANDROID)gdpa(dev, "vkAcquireImageANDROID");
    PFN_vkQueueSignalReleaseImageANDROID pRel = (PFN_vkQueueSignalReleaseImageANDROID)gdpa(dev, "vkQueueSignalReleaseImageANDROID");
    PFN_vkCreateBuffer pCB = (PFN_vkCreateBuffer)gdpa(dev, "vkCreateBuffer");
    PFN_vkDestroyBuffer pDB = (PFN_vkDestroyBuffer)gdpa(dev, "vkDestroyBuffer");
    PFN_vkGetBufferMemoryRequirements pGBMR = (PFN_vkGetBufferMemoryRequirements)gdpa(dev, "vkGetBufferMemoryRequirements");
    PFN_vkBindBufferMemory pBBM = (PFN_vkBindBufferMemory)gdpa(dev, "vkBindBufferMemory");
    PFN_vkCreateImage pCreateImg = (PFN_vkCreateImage)gdpa(dev, "vkCreateImage");
    PFN_vkDestroyImage pDestroyImg = (PFN_vkDestroyImage)gdpa(dev, "vkDestroyImage");
    PFN_vkCreateImageView pCreateIV = (PFN_vkCreateImageView)gdpa(dev, "vkCreateImageView");
    PFN_vkDestroyImageView pDestroyIV = (PFN_vkDestroyImageView)gdpa(dev, "vkDestroyImageView");
    PFN_vkGetImageMemoryRequirements pGIMR = (PFN_vkGetImageMemoryRequirements)gdpa(dev, "vkGetImageMemoryRequirements");
    PFN_vkAllocateMemory pAM = (PFN_vkAllocateMemory)gdpa(dev, "vkAllocateMemory");
    PFN_vkFreeMemory pFM = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    PFN_vkMapMemory pMM = (PFN_vkMapMemory)gdpa(dev, "vkMapMemory");
    PFN_vkUnmapMemory pUM = (PFN_vkUnmapMemory)gdpa(dev, "vkUnmapMemory");
    PFN_vkBindImageMemory pBIM = (PFN_vkBindImageMemory)gdpa(dev, "vkBindImageMemory");
    PFN_vkCreateSampler pCSamp = (PFN_vkCreateSampler)gdpa(dev, "vkCreateSampler");
    PFN_vkDestroySampler pDSamp = (PFN_vkDestroySampler)gdpa(dev, "vkDestroySampler");
    PFN_vkCreateDescriptorSetLayout pCDSL = (PFN_vkCreateDescriptorSetLayout)gdpa(dev, "vkCreateDescriptorSetLayout");
    PFN_vkDestroyDescriptorSetLayout pDDSL = (PFN_vkDestroyDescriptorSetLayout)gdpa(dev, "vkDestroyDescriptorSetLayout");
    PFN_vkCreateDescriptorPool pCDP = (PFN_vkCreateDescriptorPool)gdpa(dev, "vkCreateDescriptorPool");
    PFN_vkDestroyDescriptorPool pDDP = (PFN_vkDestroyDescriptorPool)gdpa(dev, "vkDestroyDescriptorPool");
    PFN_vkAllocateDescriptorSets pADS = (PFN_vkAllocateDescriptorSets)gdpa(dev, "vkAllocateDescriptorSets");
    PFN_vkUpdateDescriptorSets pUDS = (PFN_vkUpdateDescriptorSets)gdpa(dev, "vkUpdateDescriptorSets");
    PFN_vkCreateShaderModule pCSM = (PFN_vkCreateShaderModule)gdpa(dev, "vkCreateShaderModule");
    PFN_vkDestroyShaderModule pDSM = (PFN_vkDestroyShaderModule)gdpa(dev, "vkDestroyShaderModule");
    PFN_vkCreatePipelineLayout pCPL = (PFN_vkCreatePipelineLayout)gdpa(dev, "vkCreatePipelineLayout");
    PFN_vkDestroyPipelineLayout pDPL = (PFN_vkDestroyPipelineLayout)gdpa(dev, "vkDestroyPipelineLayout");
    PFN_vkCreateGraphicsPipelines pCGP = (PFN_vkCreateGraphicsPipelines)gdpa(dev, "vkCreateGraphicsPipelines");
    PFN_vkDestroyPipeline pDP = (PFN_vkDestroyPipeline)gdpa(dev, "vkDestroyPipeline");
    PFN_vkCreateCommandPool pCCP = (PFN_vkCreateCommandPool)gdpa(dev, "vkCreateCommandPool");
    PFN_vkDestroyCommandPool pDCP = (PFN_vkDestroyCommandPool)gdpa(dev, "vkDestroyCommandPool");
    PFN_vkAllocateCommandBuffers pACB = (PFN_vkAllocateCommandBuffers)gdpa(dev, "vkAllocateCommandBuffers");
    PFN_vkBeginCommandBuffer pBCB = (PFN_vkBeginCommandBuffer)gdpa(dev, "vkBeginCommandBuffer");
    PFN_vkEndCommandBuffer pECB = (PFN_vkEndCommandBuffer)gdpa(dev, "vkEndCommandBuffer");
    PFN_vkCmdCopyBufferToImage pCB2I = (PFN_vkCmdCopyBufferToImage)gdpa(dev, "vkCmdCopyBufferToImage");
    PFN_vkCmdBlitImage pBlit = (PFN_vkCmdBlitImage)gdpa(dev, "vkCmdBlitImage");
    PFN_vkCmdPipelineBarrier pCPB = (PFN_vkCmdPipelineBarrier)gdpa(dev, "vkCmdPipelineBarrier");
    PFN_vkCmdBeginRendering pCBR = (PFN_vkCmdBeginRendering)gdpa(dev, "vkCmdBeginRendering");
    PFN_vkCmdEndRendering pCER = (PFN_vkCmdEndRendering)gdpa(dev, "vkCmdEndRendering");
    PFN_vkCmdBindPipeline pCBP = (PFN_vkCmdBindPipeline)gdpa(dev, "vkCmdBindPipeline");
    PFN_vkCmdBindDescriptorSets pCBDS = (PFN_vkCmdBindDescriptorSets)gdpa(dev, "vkCmdBindDescriptorSets");
    PFN_vkCmdBindVertexBuffers pCBVB = (PFN_vkCmdBindVertexBuffers)gdpa(dev, "vkCmdBindVertexBuffers");
    PFN_vkCmdBindIndexBuffer pCBIB = (PFN_vkCmdBindIndexBuffer)gdpa(dev, "vkCmdBindIndexBuffer");
    PFN_vkCmdSetViewport pCSV = (PFN_vkCmdSetViewport)gdpa(dev, "vkCmdSetViewport");
    PFN_vkCmdSetScissor pCSS = (PFN_vkCmdSetScissor)gdpa(dev, "vkCmdSetScissor");
    PFN_vkCmdDrawIndexed pDrawIdx = (PFN_vkCmdDrawIndexed)gdpa(dev, "vkCmdDrawIndexed");
    PFN_vkCmdDraw pDraw = (PFN_vkCmdDraw)gdpa(dev, "vkCmdDraw");
    PFN_vkCreateSemaphore pCSem = (PFN_vkCreateSemaphore)gdpa(dev, "vkCreateSemaphore");
    PFN_vkDestroySemaphore pDSem = (PFN_vkDestroySemaphore)gdpa(dev, "vkDestroySemaphore");
    PFN_vkQueueSubmit pQS = (PFN_vkQueueSubmit)gdpa(dev, "vkQueueSubmit");
    PFN_vkQueueWaitIdle pQWI = (PFN_vkQueueWaitIdle)gdpa(dev, "vkQueueWaitIdle");
    PFN_vkDestroyDevice pDD = (PFN_vkDestroyDevice)gdpa(dev, "vkDestroyDevice");

    VkQueue q = VK_NULL_HANDLE; pGQ(dev, 0, 0, &q);
    const uint32_t W = 640, H = 360;

    uint64_t cons = 0, prod = 0;
    pGU2(dev, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 0, &cons, &prod);
    AHardwareBuffer_Desc desc = { .width = W, .height = H, .layers = 1, .format = 1, .usage = cons | prod | 0x3ULL | 0x200ULL };
    AHardwareBuffer *ahb = NULL;
    if (ahb_alloc(&desc, &ahb) != 0 || !ahb) return 4;
    AHardwareBuffer_Desc actual = {0}; ahb_describe(ahb, &actual);
    const native_handle_t *nh = ahb_get_handle(ahb);
    printf("[AHB] %ux%u stride=%u cons=0x%llx prod=0x%llx\n", actual.width, actual.height, actual.stride, (unsigned long long)cons, (unsigned long long)prod);

    void *cpu_ptr = NULL;
    if (ahb_lock(ahb, 0x33ULL, -1, NULL, &cpu_ptr) == 0 && cpu_ptr) {
        memset(cpu_ptr, 0, (size_t)actual.stride * H * 4);
        ahb_unlock(ahb, NULL);
    }

    VkNativeBufferANDROID_local anb = {
        .sType = VK_STRUCTURE_TYPE_NATIVE_BUFFER_ANDROID_LOCAL, .handle = nh,
        .stride = (int)actual.stride, .format = (int)actual.format,
        .usage = (int)(cons | prod), .usage2 = { .consumer = cons, .producer = prod },
    };
    VkImageCreateInfo swci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = &anb,
        .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { W, H, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
    };
    VkImage swap_img = VK_NULL_HANDLE;
    if (pCreateImg(dev, &swci, NULL, &swap_img) != VK_SUCCESS) return 5;

    /* Offscreen OPTIMAL render target + D32 depth attachment */
    VkImage off_img = VK_NULL_HANDLE, depth_img = VK_NULL_HANDLE, bc1_img = VK_NULL_HANDLE;
    VkImageCreateInfo offci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { W, H, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
    };
    pCreateImg(dev, &offci, NULL, &off_img);
    VkMemoryRequirements mr; pGIMR(dev, off_img, &mr);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = 0 };
    VkDeviceMemory off_mem = VK_NULL_HANDLE, depth_mem = VK_NULL_HANDLE, bc1_mem = VK_NULL_HANDLE;
    pAM(dev, &mai, NULL, &off_mem); pBIM(dev, off_img, off_mem, 0);
    VkImageViewCreateInfo ivci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = off_img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkImageView off_iv = VK_NULL_HANDLE; pCreateIV(dev, &ivci, NULL, &off_iv);

    VkImageCreateInfo depci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_D32_SFLOAT, .extent = { W, H, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
    };
    pCreateImg(dev, &depci, NULL, &depth_img);
    pGIMR(dev, depth_img, &mr); mai.allocationSize = mr.size;
    pAM(dev, &mai, NULL, &depth_mem); pBIM(dev, depth_img, depth_mem, 0);
    ivci.image = depth_img; ivci.format = VK_FORMAT_D32_SFLOAT; ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    VkImageView depth_iv = VK_NULL_HANDLE; pCreateIV(dev, &ivci, NULL, &depth_iv);

    /* BC1 16x16 checkerboard texture (4x4 blocks: alternating gold & cyan) */
    VkImageCreateInfo bcci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, .extent = { 16, 16, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
    };
    pCreateImg(dev, &bcci, NULL, &bc1_img);
    pGIMR(dev, bc1_img, &mr); mai.allocationSize = mr.size;
    pAM(dev, &mai, NULL, &bc1_mem); pBIM(dev, bc1_img, bc1_mem, 0);
    ivci.image = bc1_img; ivci.format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageView bc1_iv = VK_NULL_HANDLE; pCreateIV(dev, &ivci, NULL, &bc1_iv);

    /* Staging + Vertex + Index buffers on memoryType 1 (DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT) */
    VkBuffer stg_buf = VK_NULL_HANDLE, vb_buf = VK_NULL_HANDLE, ib_buf = VK_NULL_HANDLE;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
    pCB(dev, &bci, NULL, &stg_buf);
    bci.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT; pCB(dev, &bci, NULL, &vb_buf);
    bci.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT; pCB(dev, &bci, NULL, &ib_buf);
    VkDeviceMemory stg_mem = VK_NULL_HANDLE, vb_mem = VK_NULL_HANDLE, ib_mem = VK_NULL_HANDLE;
    pGBMR(dev, stg_buf, &mr); mai.allocationSize = mr.size; mai.memoryTypeIndex = 1;
    pAM(dev, &mai, NULL, &stg_mem); pBBM(dev, stg_buf, stg_mem, 0);
    pAM(dev, &mai, NULL, &vb_mem); pBBM(dev, vb_buf, vb_mem, 0);
    pAM(dev, &mai, NULL, &ib_mem); pBBM(dev, ib_buf, ib_mem, 0);

    uint8_t *mp = NULL;
    pMM(dev, stg_mem, 0, 4096, 0, (void **)&mp);
    for (int by = 0; by < 4; ++by) {
        for (int bx = 0; bx < 4; ++bx) {
            uint16_t c = ((bx ^ by) & 1) ? 0x07FF : 0xFFE0; /* cyan vs yellow-gold RGB565 */
            uint8_t *blk = mp + (by * 4 + bx) * 8;
            blk[0] = c & 0xFF; blk[1] = c >> 8; blk[2] = c & 0xFF; blk[3] = c >> 8;
            blk[4] = blk[5] = blk[6] = blk[7] = 0;
        }
    }
    pUM(dev, stg_mem);

    const float verts[] = {
        -0.75f, -0.75f, 0.0f, 0.0f,
         0.75f, -0.75f, 1.0f, 0.0f,
         0.75f,  0.75f, 1.0f, 1.0f,
        -0.75f,  0.75f, 0.0f, 1.0f,
    };
    const uint16_t idxs[] = { 0, 1, 2, 0, 2, 3 };
    pMM(dev, vb_mem, 0, 4096, 0, (void **)&mp); memcpy(mp, verts, sizeof(verts)); pUM(dev, vb_mem);
    pMM(dev, ib_mem, 0, 4096, 0, (void **)&mp); memcpy(mp, idxs, sizeof(idxs)); pUM(dev, ib_mem);

    VkSampler samp = VK_NULL_HANDLE;
    VkSamplerCreateInfo smpci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST };
    pCSamp(dev, &smpci, NULL, &samp);

    VkDescriptorSetLayoutBinding dslb = { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT };
    VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &dslb };
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE; pCDSL(dev, &dslci, NULL, &dsl);
    VkDescriptorPoolSize dps = { .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 2 };
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 2, .poolSizeCount = 1, .pPoolSizes = &dps };
    VkDescriptorPool dpool = VK_NULL_HANDLE; pCDP(dev, &dpci, NULL, &dpool);
    VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dpool, .descriptorSetCount = 1, .pSetLayouts = &dsl };
    VkDescriptorSet dset = VK_NULL_HANDLE; pADS(dev, &dsai, &dset);
    VkDescriptorImageInfo dii = { .sampler = samp, .imageView = bc1_iv, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet wds = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii };
    pUDS(dev, 1, &wds, 0, NULL);

    VkShaderModule vs_mod = VK_NULL_HANDLE, fs_mod = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo vsci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_alpha3_tex_vs_spv), .pCode = g_alpha3_tex_vs_spv };
    VkShaderModuleCreateInfo fsci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_alpha3_tex_fs_spv), .pCode = g_alpha3_tex_fs_spv };
    pCSM(dev, &vsci, NULL, &vs_mod); pCSM(dev, &fsci, NULL, &fs_mod);
    VkPipelineLayout pl = VK_NULL_HANDLE;
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl };
    pCPL(dev, &plci, NULL, &pl);

    VkVertexInputBindingDescription vbd = { .binding = 0, .stride = 16, .inputRate = VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription vad[2] = {
        { .location = 0, .binding = 0, .format = VK_FORMAT_R32G32_SFLOAT, .offset = 0 },
        { .location = 1, .binding = 0, .format = VK_FORMAT_R32G32_SFLOAT, .offset = 8 },
    };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &vbd, .vertexAttributeDescriptionCount = 2, .pVertexAttributeDescriptions = vad };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineDepthStencilStateCreateInfo dsz = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE, .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL };
    VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xF };
    VkPipelineColorBlendStateCreateInfo cbs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cba };
    VkDynamicState dstates[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dyn = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dstates };
    VkFormat cfmt = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo prci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &cfmt, .depthAttachmentFormat = VK_FORMAT_D32_SFLOAT };
    VkPipelineRenderingCreateInfo prci_z = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .depthAttachmentFormat = VK_FORMAT_D32_SFLOAT };
    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs_mod, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs_mod, .pName = "main" },
    };
    VkGraphicsPipelineCreateInfo gpci_z = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &prci_z, .stageCount = 1, .pStages = stages, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &dsz, .pDynamicState = &dyn, .layout = pl };
    VkGraphicsPipelineCreateInfo gpci_c = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &prci, .stageCount = 2, .pStages = stages, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &dsz, .pColorBlendState = &cbs, .pDynamicState = &dyn, .layout = pl };
    VkPipeline pipe_z = VK_NULL_HANDLE, pipe_c = VK_NULL_HANDLE;
    pCGP(dev, VK_NULL_HANDLE, 1, &gpci_z, NULL, &pipe_z);
    pCGP(dev, VK_NULL_HANDLE, 1, &gpci_c, NULL, &pipe_c);

    VkImageView swap_iv = VK_NULL_HANDLE;
    VkImageViewCreateInfo sivci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = swap_img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    pCreateIV(dev, &sivci, NULL, &swap_iv);

    VkDescriptorSet dset_pres = VK_NULL_HANDLE;
    pADS(dev, &dsai, &dset_pres);
    VkDescriptorImageInfo dii_off = { .sampler = samp, .imageView = off_iv, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet wds_off = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset_pres, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii_off };
    pUDS(dev, 1, &wds_off, 0, NULL);

    VkShaderModule pres_vs = VK_NULL_HANDLE, pres_fs = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo pvsci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(spv_vs_tri), .pCode = spv_vs_tri };
    VkShaderModuleCreateInfo pfsci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(spv_fs_tex), .pCode = spv_fs_tex };
    pCSM(dev, &pvsci, NULL, &pres_vs); pCSM(dev, &pfsci, NULL, &pres_fs);

    VkPipelineShaderStageCreateInfo p_stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = pres_vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = pres_fs, .pName = "main" },
    };
    VkPipelineVertexInputStateCreateInfo p_vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo p_ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineRenderingCreateInfo p_rci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &cfmt };
    VkGraphicsPipelineCreateInfo p_gpci = gpci_c;
    p_gpci.pNext = &p_rci; p_gpci.pStages = p_stages; p_gpci.pVertexInputState = &p_vi; p_gpci.pDepthStencilState = &p_ds;
    VkPipeline pipe_pres = VK_NULL_HANDLE;
    pCGP(dev, VK_NULL_HANDLE, 1, &p_gpci, NULL, &pipe_pres);

    VkCommandPool cp = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = 0 };
    pCCP(dev, &cpci, NULL, &cp);
    VkCommandBuffer cmd_init = VK_NULL_HANDLE, cmd = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    pACB(dev, &cbai, &cmd_init); pACB(dev, &cbai, &cmd);

    /* Upload & GPU-decode BC1 texture once */
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    pBCB(cmd_init, &bi);
    VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 16, 16, 1 } };
    pCB2I(cmd_init, stg_buf, bc1_img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    VkImageMemoryBarrier bc_bar = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT, .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, .image = bc1_img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    pCPB(cmd_init, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &bc_bar);
    pECB(cmd_init);
    VkSubmitInfo si_init = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd_init };
    pQS(q, 1, &si_init, VK_NULL_HANDLE);
    pQWI(q);

    /* Record reusable 3-pass frame: Depth prepass -> Textured Indexed Quad (offscreen RT) -> Blit to AHB */
    VkViewport vport = { 0.0f, 0.0f, (float)W, (float)H, 0.0f, 1.0f };
    VkRect2D sciss = { { 0, 0 }, { W, H } };
    VkDeviceSize vb_off = 0;

    pBCB(cmd, &bi);
    VkRenderingAttachmentInfo d_att = { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = depth_iv, .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue = { .depthStencil = { 1.0f, 0 } } };
    VkRenderingInfo ri_z = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = sciss, .layerCount = 1, .pDepthAttachment = &d_att };
    pCBR(cmd, &ri_z);
    pCBP(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_z);
    pCSV(cmd, 0, 1, &vport); pCSS(cmd, 0, 1, &sciss);
    pCBVB(cmd, 0, 1, &vb_buf, &vb_off); pCBIB(cmd, ib_buf, 0, VK_INDEX_TYPE_UINT16);
    pDrawIdx(cmd, 6, 1, 0, 0, 0);
    pCER(cmd);

    VkRenderingAttachmentInfo c_att = { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = off_iv, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue = { .color = { .float32 = { 0.07f, 0.12f, 0.25f, 1.0f } } } };
    d_att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    VkRenderingInfo ri_c = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = sciss, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &c_att, .pDepthAttachment = &d_att };
    pCBR(cmd, &ri_c);
    pCBP(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_c);
    pCBDS(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &dset, 0, NULL);
    pCSV(cmd, 0, 1, &vport); pCSS(cmd, 0, 1, &sciss);
    pCBVB(cmd, 0, 1, &vb_buf, &vb_off); pCBIB(cmd, ib_buf, 0, VK_INDEX_TYPE_UINT16);
    pDrawIdx(cmd, 6, 1, 0, 0, 0);
    pCER(cmd);

    /* Eden-exact Present Pass: transition off_img -> SHADER_READ_ONLY_OPTIMAL,
     * render into real Android AHardwareBuffer via non-indexed vkCmdDraw(3,1,0,0)
     * (gl_VertexIndex, 0 VBs, COMBINED_IMAGE_SAMPLER, ZERO vkCmdBlitImage). */
    VkImageMemoryBarrier bars[2] = {
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT, .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, .image = off_img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } },
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .image = swap_img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } },
    };
    pCPB(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 2, bars);
    VkRenderingAttachmentInfo p_att = { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = swap_iv, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue = { .color = { .float32 = { 0, 0, 0, 1 } } } };
    VkRenderingInfo ri_p = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = sciss, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &p_att };
    pCBR(cmd, &ri_p);
    pCBP(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_pres);
    pCBDS(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &dset_pres, 0, NULL);
    pCSV(cmd, 0, 1, &vport); pCSS(cmd, 0, 1, &sciss);
    pDraw(cmd, 3, 1, 0, 0);
    pCER(cmd);
    VkImageMemoryBarrier to_pres = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT, .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, .image = swap_img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    pCPB(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &to_pres);
    pECB(cmd);

    VkSemaphore sem_acq = VK_NULL_HANDLE, sem_rel = VK_NULL_HANDLE;
    VkSemaphoreCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    pCSem(dev, &sci, NULL, &sem_acq); pCSem(dev, &sci, NULL, &sem_rel);

    pAcq(dev, swap_img, -1, sem_acq, VK_NULL_HANDLE);
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &sem_acq, .pWaitDstStageMask = &wait_stage, .commandBufferCount = 1, .pCommandBuffers = &cmd, .signalSemaphoreCount = 1, .pSignalSemaphores = &sem_rel };
    pQS(q, 1, &si, VK_NULL_HANDLE);
    int rfd = -2;
    pRel(q, 1, &sem_rel, swap_img, &rfd);
    if (rfd >= 0) close(rfd);

    uint8_t *px = NULL;
    if (ahb_lock(ahb, 0x3ULL, -1, NULL, (void **)&px) != 0 || !px) return 8;
    uint64_t non_black = 0, quad_px = 0;
    for (uint32_t y = 0; y < H; ++y) {
        const uint8_t *row = px + (size_t)y * actual.stride * 4;
        for (uint32_t x = 0; x < W; ++x) {
            if (row[x*4+0] || row[x*4+1] || row[x*4+2]) non_black++;
            if (row[x*4+0] > 100 || row[x*4+1] > 100) quad_px++;
        }
    }
    const uint8_t *corner = px;
    const uint8_t *q1 = px + (size_t)(H/3) * actual.stride * 4 + (size_t)(W/3) * 4;
    const uint8_t *q2 = px + (size_t)(H/2) * actual.stride * 4 + (size_t)(W/2) * 4;
    double nb_pct = 100.0 * (double)non_black / (double)(W * H);
    double q_pct = 100.0 * (double)quad_px / (double)(W * H);
    printf("[EDEN PRESENT PROOF (NONIDX 0VB)] corner=(%u,%u,%u,%u) q1=(%u,%u,%u,%u) q2=(%u,%u,%u,%u) non_black=%.1f%% quad_cov=%.1f%%\n",
           corner[0], corner[1], corner[2], corner[3], q1[0], q1[1], q1[2], q1[3], q2[0], q2[1], q2[2], q2[3], nb_pct, q_pct);

    FILE *fp = fopen("/data/user/0/com.agy/files/mali_panvk/parsnip_eden_present_proof.ppm", "wb");
    if (fp) {
        fprintf(fp, "P6\n%u %u\n255\n", W, H);
        for (uint32_t y = 0; y < H; ++y) {
            const uint8_t *row = px + (size_t)y * actual.stride * 4;
            for (uint32_t x = 0; x < W; ++x) fwrite(row + x*4, 1, 3, fp);
        }
        fclose(fp);
    }
    ahb_unlock(ahb, NULL);

    if (nb_pct < 90.0 || q_pct < 30.0) {
        fprintf(stderr, "FAIL: 3-pass offscreen->blit->AHB render proof failed (nb=%.1f%% quad=%.1f%%)!\n", nb_pct, q_pct);
        return 9;
    }

    const int NFRAMES = 300;
    double t0 = now_ms();
    for (int f = 0; f < NFRAMES; ++f) {
        pAcq(dev, swap_img, -1, sem_acq, VK_NULL_HANDLE);
        pQS(q, 1, &si, VK_NULL_HANDLE);
        int fd2 = -1;
        pRel(q, 1, &sem_rel, swap_img, &fd2);
        if (fd2 >= 0) close(fd2);
    }
    pQWI(q);
    double ms_tot = now_ms() - t0;
    printf("[EDEN PRESENT BENCH 300F] %d frames in %.1f ms -> %.1f FPS (%.3f ms/frame)\n",
           NFRAMES, ms_tot, (NFRAMES * 1000.0) / ms_tot, ms_tot / NFRAMES);

    pDSem(dev, sem_rel, NULL); pDSem(dev, sem_acq, NULL);
    pDCP(dev, cp, NULL); pDP(dev, pipe_c, NULL); pDP(dev, pipe_z, NULL);
    pDPL(dev, pl, NULL); pDSM(dev, fs_mod, NULL); pDSM(dev, vs_mod, NULL);
    pDDP(dev, dpool, NULL); pDDSL(dev, dsl, NULL); pDSamp(dev, samp, NULL);
    pDB(dev, stg_buf, NULL); pFM(dev, stg_mem, NULL);
    pDB(dev, vb_buf, NULL); pFM(dev, vb_mem, NULL);
    pDB(dev, ib_buf, NULL); pFM(dev, ib_mem, NULL);
    pDestroyIV(dev, bc1_iv, NULL); pDestroyImg(dev, bc1_img, NULL); pFM(dev, bc1_mem, NULL);
    pDestroyIV(dev, depth_iv, NULL); pDestroyImg(dev, depth_img, NULL); pFM(dev, depth_mem, NULL);
    pDestroyIV(dev, off_iv, NULL); pDestroyImg(dev, off_img, NULL); pFM(dev, off_mem, NULL);
    pDestroyImg(dev, swap_img, NULL);
    ahb_release(ahb);
    pDD(dev, NULL); pDI(inst, NULL);
    printf("EDEN_PRESENT_PROOF_NONIDX: PASS\n");
    return 0;
}
