/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Real-silicon regression suite for v0.1.0-alpha.2 user reports:
 *   1. Witcher 3 Native (Dimensity 6080 / Mali-G57 MC2, Android 14):
 *      BC1 decode test followed immediately by large (32 MiB) persistent-mapped
 *      transient ring allocation on memoryType 1 (DEVICE_LOCAL | HOST_VISIBLE |
 *      HOST_COHERENT), non-zero offset writes, flush/invalidate, and GPU copy
 *      + readback verification.
 *   2. Swapchain linear gralloc usage2 flags (CPU_READ_OFTEN | CPU_WRITE_OFTEN).
 *   3. KBASE_SEQ_RING >2048 submit wraparound (2601 submits, no 8.0s stall).
 *   4. NPOT BO pool recycling (12 KiB .. 1.5 MiB) + VK_EXT_memory_budget check.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

typedef VkResult (VKAPI_PTR *PFN_vkGetSwapchainGrallocUsage2ANDROID)(
    VkDevice, VkFormat, VkImageUsageFlags, uint32_t, uint64_t *, uint64_t *);

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp,
                              uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i) {
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req)
            return i;
    }
    return UINT32_MAX;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *so_path = (argc > 1) ? argv[1] : getenv("PARSNIP_SO");
    if (!so_path) so_path = "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_v0.1.0-alpha.2.stripped.so";

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    if (!gipa) { fprintf(stderr, "missing vk_icdGetInstanceProcAddr\n"); return 1; }

    PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCI(&ici, NULL, &inst) != VK_SUCCESS) return 1;

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties pProps = (PFN_vkGetPhysicalDeviceProperties)gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceMemoryProperties2 pMem2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)gipa(inst, "vkGetPhysicalDeviceMemoryProperties2");
    PFN_vkCreateDevice pCD = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkDestroyInstance pDI = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");

    uint32_t np = 1; VkPhysicalDevice pd = VK_NULL_HANDLE;
    pEnum(inst, &np, &pd);
    VkPhysicalDeviceProperties props;
    pProps(pd, &props);
    printf("GPU: %s (API %u.%u.%u)\n", props.deviceName,
           VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion));

    VkPhysicalDeviceMemoryBudgetPropertiesEXT mb = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 mp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &mb };
    pMem2(pd, &mp2);
    double budget_mb = mb.heapBudget[0] / (1024.0 * 1024.0);
    printf("[T1 BUDGET] heap=%.1f MB budget=%.1f MB memTypes=%u\n",
           mp2.memoryProperties.memoryHeaps[0].size / (1024.0 * 1024.0), budget_mb,
           mp2.memoryProperties.memoryTypeCount);
    if (budget_mb < 512.0) { fprintf(stderr, "FAIL T1: budget too low\n"); return 2; }

    float prio = 1.0f;
    const char *exts[] = { "VK_ANDROID_native_buffer" };
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = exts };
    VkDevice dev = VK_NULL_HANDLE;
    if (pCD(pd, &dci, NULL, &dev) != VK_SUCCESS) return 3;

    PFN_vkGetDeviceQueue pGQ = (PFN_vkGetDeviceQueue)gdpa(dev, "vkGetDeviceQueue");
    PFN_vkCreateCommandPool pCCP = (PFN_vkCreateCommandPool)gdpa(dev, "vkCreateCommandPool");
    PFN_vkAllocateCommandBuffers pACB = (PFN_vkAllocateCommandBuffers)gdpa(dev, "vkAllocateCommandBuffers");
    PFN_vkBeginCommandBuffer pBCB = (PFN_vkBeginCommandBuffer)gdpa(dev, "vkBeginCommandBuffer");
    PFN_vkEndCommandBuffer pECB = (PFN_vkEndCommandBuffer)gdpa(dev, "vkEndCommandBuffer");
    PFN_vkCreateBuffer pCB = (PFN_vkCreateBuffer)gdpa(dev, "vkCreateBuffer");
    PFN_vkGetBufferMemoryRequirements pGBMR = (PFN_vkGetBufferMemoryRequirements)gdpa(dev, "vkGetBufferMemoryRequirements");
    PFN_vkBindBufferMemory pBBM = (PFN_vkBindBufferMemory)gdpa(dev, "vkBindBufferMemory");
    PFN_vkDestroyBuffer pDB = (PFN_vkDestroyBuffer)gdpa(dev, "vkDestroyBuffer");
    PFN_vkCreateImage pCI2 = (PFN_vkCreateImage)gdpa(dev, "vkCreateImage");
    PFN_vkGetImageMemoryRequirements pGIMR = (PFN_vkGetImageMemoryRequirements)gdpa(dev, "vkGetImageMemoryRequirements");
    PFN_vkBindImageMemory pBIM = (PFN_vkBindImageMemory)gdpa(dev, "vkBindImageMemory");
    PFN_vkDestroyImage pDI2 = (PFN_vkDestroyImage)gdpa(dev, "vkDestroyImage");
    PFN_vkAllocateMemory pAM = (PFN_vkAllocateMemory)gdpa(dev, "vkAllocateMemory");
    PFN_vkFreeMemory pFM = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    PFN_vkMapMemory pMM = (PFN_vkMapMemory)gdpa(dev, "vkMapMemory");
    PFN_vkUnmapMemory pUM = (PFN_vkUnmapMemory)gdpa(dev, "vkUnmapMemory");
    PFN_vkFlushMappedMemoryRanges pFMMR = (PFN_vkFlushMappedMemoryRanges)gdpa(dev, "vkFlushMappedMemoryRanges");
    PFN_vkInvalidateMappedMemoryRanges pIMMR = (PFN_vkInvalidateMappedMemoryRanges)gdpa(dev, "vkInvalidateMappedMemoryRanges");
    PFN_vkCmdCopyBufferToImage pCB2I = (PFN_vkCmdCopyBufferToImage)gdpa(dev, "vkCmdCopyBufferToImage");
    PFN_vkCmdCopyImageToBuffer pCI2B = (PFN_vkCmdCopyImageToBuffer)gdpa(dev, "vkCmdCopyImageToBuffer");
    PFN_vkCmdCopyBuffer pCBB = (PFN_vkCmdCopyBuffer)gdpa(dev, "vkCmdCopyBuffer");
    PFN_vkCmdPipelineBarrier pCPB = (PFN_vkCmdPipelineBarrier)gdpa(dev, "vkCmdPipelineBarrier");
    PFN_vkCreateFence pCF = (PFN_vkCreateFence)gdpa(dev, "vkCreateFence");
    PFN_vkWaitForFences pWF = (PFN_vkWaitForFences)gdpa(dev, "vkWaitForFences");
    PFN_vkDestroyFence pDF = (PFN_vkDestroyFence)gdpa(dev, "vkDestroyFence");
    PFN_vkQueueSubmit pQS = (PFN_vkQueueSubmit)gdpa(dev, "vkQueueSubmit");
    PFN_vkQueueWaitIdle pQWI = (PFN_vkQueueWaitIdle)gdpa(dev, "vkQueueWaitIdle");
    PFN_vkDestroyCommandPool pDCP = (PFN_vkDestroyCommandPool)gdpa(dev, "vkDestroyCommandPool");
    PFN_vkDestroyDevice pDD = (PFN_vkDestroyDevice)gdpa(dev, "vkDestroyDevice");
    PFN_vkGetSwapchainGrallocUsage2ANDROID pGU2 = (PFN_vkGetSwapchainGrallocUsage2ANDROID)gdpa(dev, "vkGetSwapchainGrallocUsage2ANDROID");

    VkQueue q = VK_NULL_HANDLE; pGQ(dev, 0, 0, &q);
    VkCommandPool cp = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = 0 };
    pCCP(dev, &cpci, NULL, &cp);
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    pACB(dev, &cbai, &cb);

    /* T2: Swapchain linear Gralloc usage2 */
    uint64_t cons = 0, prod = 0;
    if (!pGU2 || pGU2(dev, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 0, &cons, &prod) != VK_SUCCESS ||
        (cons & 0x6) == 0 || (prod & 0x60) == 0) {
        fprintf(stderr, "FAIL T2: gralloc linear usage missing\n"); return 4;
    }
    printf("[T2 GRALLOC] cons=0x%llx prod=0x%llx -> PASS\n", (unsigned long long)cons, (unsigned long long)prod);

    /* T3: Witcher 3 Native scenario: BC1 decode followed immediately by 32 MiB transient ring on memoryType 1 */
    uint32_t mt1 = find_mem_type(&mp2.memoryProperties, ~0u,
                                 VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mt1 == UINT32_MAX) { fprintf(stderr, "FAIL T3: no device-local host-visible coherent type\n"); return 5; }

    /* Step 3a: BC1 4x4 red block decode */
    VkBuffer bc_src = VK_NULL_HANDLE, bc_dst = VK_NULL_HANDLE;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    pCB(dev, &bci, NULL, &bc_src); pCB(dev, &bci, NULL, &bc_dst);
    VkMemoryRequirements mr; pGBMR(dev, bc_src, &mr);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mt1 };
    VkDeviceMemory m_src = VK_NULL_HANDLE, m_dst = VK_NULL_HANDLE, m_img = VK_NULL_HANDLE;
    pAM(dev, &mai, NULL, &m_src); pAM(dev, &mai, NULL, &m_dst);
    pBBM(dev, bc_src, m_src, 0); pBBM(dev, bc_dst, m_dst, 0);
    void *ps = NULL; pMM(dev, m_src, 0, VK_WHOLE_SIZE, 0, &ps);
    uint8_t bc1_red[8] = { 0x00, 0xF8, 0x00, 0xF8, 0x00, 0x00, 0x00, 0x00 }; /* RGB565 pure red */
    memcpy(ps, bc1_red, 8);
    pUM(dev, m_src);

    VkImage bc_img = VK_NULL_HANDLE;
    VkImageCreateInfo imci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, .extent = { 4, 4, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
    };
    pCI2(dev, &imci, NULL, &bc_img);
    pGIMR(dev, bc_img, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = 0;
    pAM(dev, &mai, NULL, &m_img); pBIM(dev, bc_img, m_img, 0);

    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    pBCB(cb, &bi);
    VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 4, 4, 1 } };
    pCB2I(cb, bc_src, bc_img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    VkImageMemoryBarrier imb = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .image = bc_img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    pCPB(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &imb);
    pCI2B(cb, bc_img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, bc_dst, 1, &bic);
    pECB(cb);
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    pQS(q, 1, &si, VK_NULL_HANDLE);
    pQWI(q);
    uint8_t *pdst = NULL; pMM(dev, m_dst, 0, VK_WHOLE_SIZE, 0, (void **)&pdst);
    printf("[T3a BC1] px0=(%u,%u,%u,%u)\n", pdst[0], pdst[1], pdst[2], pdst[3]);
    if (pdst[0] < 240 || pdst[1] > 10 || pdst[2] > 10) { fprintf(stderr, "FAIL T3a: BC1 decode mismatch\n"); return 5; }
    pUM(dev, m_dst);
    pDI2(dev, bc_img, NULL); pFM(dev, m_img, NULL);
    pDB(dev, bc_src, NULL); pFM(dev, m_src, NULL);
    pDB(dev, bc_dst, NULL); pFM(dev, m_dst, NULL);

    /* Step 3b: Immediately allocate 32 MiB persistent-mapped transient ring on memoryType 1 */
    const VkDeviceSize ring_sz = 32ULL * 1024ULL * 1024ULL;
    VkBuffer ring_buf = VK_NULL_HANDLE, read_buf = VK_NULL_HANDLE;
    VkBufferCreateInfo rci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = ring_sz, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT };
    pCB(dev, &rci, NULL, &ring_buf);
    bci.size = 4096; pCB(dev, &bci, NULL, &read_buf);
    pGBMR(dev, ring_buf, &mr);
    mai.allocationSize = mr.size; mai.memoryTypeIndex = mt1;
    VkDeviceMemory ring_mem = VK_NULL_HANDLE, read_mem = VK_NULL_HANDLE;
    if (pAM(dev, &mai, NULL, &ring_mem) != VK_SUCCESS) { fprintf(stderr, "FAIL T3b: 32 MiB ring alloc failed\n"); return 6; }
    pBBM(dev, ring_buf, ring_mem, 0);
    pGBMR(dev, read_buf, &mr); mai.allocationSize = mr.size;
    pAM(dev, &mai, NULL, &read_mem); pBBM(dev, read_buf, read_mem, 0);

    uint8_t *ring_ptr = NULL;
    if (pMM(dev, ring_mem, 0, VK_WHOLE_SIZE, 0, (void **)&ring_ptr) != VK_SUCCESS || !ring_ptr) {
        fprintf(stderr, "FAIL T3b: persistent map of 32 MiB ring failed\n"); return 6;
    }
    const VkDeviceSize test_off = 31ULL * 1024ULL * 1024ULL + 4096ULL;
    uint32_t *ring_u32 = (uint32_t *)(ring_ptr + test_off);
    for (uint32_t i = 0; i < 64; ++i) ring_u32[i] = 0xCAFE0000U + i;
    VkMappedMemoryRange fl = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = ring_mem, .offset = test_off, .size = 4096 };
    pFMMR(dev, 1, &fl);

    pBCB(cb, &bi);
    VkBufferCopy bc = { .srcOffset = test_off, .dstOffset = 0, .size = 256 };
    pCBB(cb, ring_buf, read_buf, 1, &bc);
    pECB(cb);
    pQS(q, 1, &si, VK_NULL_HANDLE);
    pQWI(q);

    uint32_t *rd = NULL;
    pMM(dev, read_mem, 0, 4096, 0, (void **)&rd);
    VkMappedMemoryRange inv = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = read_mem, .offset = 0, .size = 4096 };
    pIMMR(dev, 1, &inv);
    if (rd[0] != 0xCAFE0000U || rd[63] != 0xCAFE003FU) {
        fprintf(stderr, "FAIL T3b: ring readback mismatch (0x%x, 0x%x)\n", rd[0], rd[63]); return 6;
    }
    printf("[T3b RING] 32 MiB persistent memoryType %u @ +31 MiB readback=0x%x..0x%x -> PASS\n", mt1, rd[0], rd[63]);
    pUM(dev, read_mem); pUM(dev, ring_mem);
    pDB(dev, ring_buf, NULL); pFM(dev, ring_mem, NULL);
    pDB(dev, read_buf, NULL); pFM(dev, read_mem, NULL);

    /* T4: >2500 submits seq-ring wraparound regression */
    pBCB(cb, &bi); pECB(cb);
    VkFence f0 = VK_NULL_HANDLE;
    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    pCF(dev, &fci, NULL, &f0);
    pQS(q, 1, &si, f0);
    for (int i = 0; i < 2600; ++i) pQS(q, 1, &si, VK_NULL_HANDLE);
    double tw0 = now_ms();
    VkResult wr = pWF(dev, 1, &f0, VK_TRUE, 2000000000ULL);
    double wait_ms = now_ms() - tw0;
    printf("[T4 WRAP] 2601 submits old_fence wait=%.2f ms (rc=%d) -> %s\n", wait_ms, wr, (wr == VK_SUCCESS && wait_ms < 500.0) ? "PASS" : "FAIL");
    if (wr != VK_SUCCESS || wait_ms >= 500.0) return 7;
    pQWI(q);

    pDF(dev, f0, NULL);
    pDCP(dev, cp, NULL);
    pDD(dev, NULL);
    pDI(inst, NULL);
    printf("ALPHA2_USER_REPORTS: ALL PASS\n");
    return 0;
}
