/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 */
#define _GNU_SOURCE
#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <hardware/hwvulkan.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define CHECK_VK(call) do { \
    VkResult _r = (call); \
    if (_r != VK_SUCCESS) { \
        fprintf(stderr, "VK ERROR %d at %s:%d (%s)\n", _r, __FILE__, __LINE__, #call); \
        return 1; \
    } \
} while (0)

static long read_vmrss_kib(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[256];
    long rss = -1;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "VmRSS:", 6) == 0) { sscanf(line + 6, "%ld", &rss); break; }
    }
    fclose(f);
    return rss;
}

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if ((bits & (1u << i)) && ((mp->memoryTypes[i].propertyFlags & req) == req))
            return i;
    }
    return UINT32_MAX;
}

int main(int argc, char **argv) {
    const char *drv = argc > 1 ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r9.stripped.so";
    void *h = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }

    hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(h, HAL_MODULE_INFO_SYM_AS_STR);
    if (!hmi) { fprintf(stderr, "HMI missing\n"); return 1; }
    hwvulkan_device_t *hwdev = NULL;
    if (hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, (hw_device_t **)&hwdev) != 0) {
        fprintf(stderr, "HMI open failed\n"); return 1;
    }

    PFN_vkGetInstanceProcAddr gipa = hwdev->GetInstanceProcAddr;
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "ParsnipR9", .apiVersion = VK_MAKE_API_VERSION(0, 1, 4, 0) };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(hwdev->CreateInstance(&ici, NULL, &inst));

    #define IPROC(n) PFN_##n p_##n = (PFN_##n)gipa(inst, #n)
    IPROC(vkDestroyInstance);
    IPROC(vkEnumeratePhysicalDevices);
    IPROC(vkGetPhysicalDeviceProperties2);
    IPROC(vkGetPhysicalDeviceMemoryProperties);
    IPROC(vkGetPhysicalDeviceQueueFamilyProperties);
    IPROC(vkCreateDevice);
    IPROC(vkGetDeviceProcAddr);

    uint32_t pcount = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(p_vkEnumeratePhysicalDevices(inst, &pcount, &phys));

    VkPhysicalDeviceDriverProperties drv_props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 props2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv_props };
    p_vkGetPhysicalDeviceProperties2(phys, &props2);
    printf("[R9 HUD]    deviceName=\"%s\" | driverInfo=\"%s\" | API=%u.%u.%u\n",
           props2.properties.deviceName, drv_props.driverInfo,
           VK_API_VERSION_MAJOR(props2.properties.apiVersion),
           VK_API_VERSION_MINOR(props2.properties.apiVersion),
           VK_API_VERSION_PATCH(props2.properties.apiVersion));

    uint32_t qcount = 0;
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, NULL);
    VkQueueFamilyProperties *qprops = calloc(qcount, sizeof(*qprops));
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, qprops);
    uint32_t qfam = 0;
    for (uint32_t i = 0; i < qcount; i++) {
        if ((qprops[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
            (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) { qfam = i; break; }
    }
    free(qprops);

    const char *en_exts[] = { "VK_EXT_map_memory_placed", "VK_KHR_external_memory_fd" };
    VkPhysicalDeviceMapMemoryPlacedFeaturesEXT en_placed = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAP_MEMORY_PLACED_FEATURES_EXT,
        .memoryMapPlaced = VK_TRUE,
    };
    VkPhysicalDeviceVulkan13Features en_vk13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .pNext = &en_placed,
        .dynamicRendering = VK_TRUE,
    };
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qfam, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &en_vk13,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
        .enabledExtensionCount = 2, .ppEnabledExtensionNames = en_exts,
    };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateDevice(phys, &dci, NULL, &dev));

    #define DPROC(n) PFN_##n p_##n = (PFN_##n)p_vkGetDeviceProcAddr(dev, #n)
    DPROC(vkDestroyDevice);
    DPROC(vkGetDeviceQueue);
    DPROC(vkCreateBuffer);
    DPROC(vkDestroyBuffer);
    DPROC(vkGetBufferMemoryRequirements);
    DPROC(vkAllocateMemory);
    DPROC(vkFreeMemory);
    DPROC(vkBindBufferMemory);
    DPROC(vkMapMemory2);
    DPROC(vkUnmapMemory2);
    DPROC(vkGetMemoryFdKHR);
    DPROC(vkCreateImage);
    DPROC(vkDestroyImage);
    DPROC(vkGetImageMemoryRequirements);
    DPROC(vkBindImageMemory);
    DPROC(vkCreateImageView);
    DPROC(vkDestroyImageView);
    DPROC(vkCreateCommandPool);
    DPROC(vkDestroyCommandPool);
    DPROC(vkAllocateCommandBuffers);
    DPROC(vkBeginCommandBuffer);
    DPROC(vkEndCommandBuffer);
    DPROC(vkCmdPipelineBarrier);
    DPROC(vkCmdCopyBuffer);
    DPROC(vkCmdBeginRendering);
    DPROC(vkCmdEndRendering);
    DPROC(vkCmdCopyImageToBuffer);
    DPROC(vkQueueSubmit);
    DPROC(vkQueueWaitIdle);

    VkQueue q = VK_NULL_HANDLE;
    p_vkGetDeviceQueue(dev, qfam, 0, &q);
    VkPhysicalDeviceMemoryProperties mp;
    p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);

    VkCommandPool cp = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qfam, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    CHECK_VK(p_vkCreateCommandPool(dev, &cpci, NULL, &cp));
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    CHECK_VK(p_vkAllocateCommandBuffers(dev, &cbai, &cb));

    /* ===== TEST 1: VK_EXT_map_memory_placed at Wine-style fixed VA ===== */
    const size_t SZ = 65536;
    void *fixed_va = mmap(NULL, SZ, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (fixed_va == MAP_FAILED) { fprintf(stderr, "reserve VA failed\n"); return 1; }

    VkBuffer b_src = VK_NULL_HANDLE, b_dst = VK_NULL_HANDLE;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = SZ, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    CHECK_VK(p_vkCreateBuffer(dev, &bci, NULL, &b_src));
    CHECK_VK(p_vkCreateBuffer(dev, &bci, NULL, &b_dst));
    VkMemoryRequirements mr;
    p_vkGetBufferMemoryRequirements(dev, b_src, &mr);
    uint32_t host_mt = find_mem_type(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    VkExportMemoryAllocateInfo exp_ai = {
        .sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
    };
    VkMemoryAllocateInfo mai_src = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &exp_ai, .allocationSize = mr.size, .memoryTypeIndex = host_mt };
    VkMemoryAllocateInfo mai_dst = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = host_mt };
    VkDeviceMemory mem_src = VK_NULL_HANDLE, mem_dst = VK_NULL_HANDLE;
    CHECK_VK(p_vkAllocateMemory(dev, &mai_src, NULL, &mem_src));
    CHECK_VK(p_vkAllocateMemory(dev, &mai_dst, NULL, &mem_dst));
    CHECK_VK(p_vkBindBufferMemory(dev, b_src, mem_src, 0));
    CHECK_VK(p_vkBindBufferMemory(dev, b_dst, mem_dst, 0));

    VkMemoryMapPlacedInfoEXT placed_info = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_MAP_PLACED_INFO_EXT,
        .pPlacedAddress = fixed_va,
    };
    VkMemoryMapInfo mmi = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_MAP_INFO,
        .pNext = &placed_info,
        .flags = VK_MEMORY_MAP_PLACED_BIT_EXT,
        .memory = mem_src,
        .offset = 0,
        .size = SZ,
    };
    void *mapped_va = NULL;
    CHECK_VK(p_vkMapMemory2(dev, &mmi, &mapped_va));
    uint32_t *u_src = (uint32_t *)mapped_va;
    u_src[0] = 0x13579BDFU;
    u_src[1] = 0xCAFEBABEU;

    /* Copy via GPU from placed mem_src -> mem_dst */
    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK_VK(p_vkBeginCommandBuffer(cb, &cbbi));
    VkBufferCopy bc = { 0, 0, SZ };
    p_vkCmdCopyBuffer(cb, b_src, b_dst, 1, &bc);
    CHECK_VK(p_vkEndCommandBuffer(cb));
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    CHECK_VK(p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(p_vkQueueWaitIdle(q));

    VkMemoryMapInfo mmi_dst = { .sType = VK_STRUCTURE_TYPE_MEMORY_MAP_INFO, .memory = mem_dst, .offset = 0, .size = SZ };
    void *dst_va = NULL;
    CHECK_VK(p_vkMapMemory2(dev, &mmi_dst, &dst_va));
    uint32_t *u_dst = (uint32_t *)dst_va;
    int placed_ok = (mapped_va == fixed_va && u_dst[0] == 0x13579BDFU && u_dst[1] == 0xCAFEBABEU);
    printf("[R9 PLACED] req=%p got=%p gpu_copy=(0x%08x,0x%08x) -> %s\n",
           fixed_va, mapped_va, u_dst[0], u_dst[1], placed_ok ? "PASS" : "FAIL");
    if (!placed_ok) return 1;

    /* ===== TEST 2: vkGetMemoryFdKHR dma-buf export ===== */
    int exp_fd = -1;
    VkMemoryGetFdInfoKHR gfdi = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR,
        .memory = mem_src,
        .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
    };
    CHECK_VK(p_vkGetMemoryFdKHR(dev, &gfdi, &exp_fd));
    uint32_t *fd_map = (uint32_t *)mmap(NULL, SZ, PROT_READ, MAP_SHARED, exp_fd, 0);
    int fd_ok = (exp_fd >= 0 && fd_map != MAP_FAILED && fd_map[0] == 0x13579BDFU && fd_map[1] == 0xCAFEBABEU);
    printf("[R9 DMABUF] exported_fd=%d readback=(0x%08x,0x%08x) -> %s\n",
           exp_fd, fd_map != MAP_FAILED ? fd_map[0] : 0, fd_map != MAP_FAILED ? fd_map[1] : 0, fd_ok ? "PASS" : "FAIL");
    if (fd_map != MAP_FAILED) munmap(fd_map, SZ);
    if (exp_fd >= 0) close(exp_fd);
    if (!fd_ok) return 1;

    VkMemoryUnmapInfo mui = { .sType = VK_STRUCTURE_TYPE_MEMORY_UNMAP_INFO, .flags = VK_MEMORY_UNMAP_RESERVE_BIT_EXT, .memory = mem_src };
    CHECK_VK(p_vkUnmapMemory2(dev, &mui));
    munmap(fixed_va, SZ);

    /* ===== TEST 3: 6-Face Cubemap VK_ATTACHMENT_LOAD_OP_LOAD ===== */
    const uint32_t CW = 16, CH = 16;
    VkImage cube = VK_NULL_HANDLE;
    VkImageCreateInfo cici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { CW, CH, 1 },
        .mipLevels = 1, .arrayLayers = 6,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    CHECK_VK(p_vkCreateImage(dev, &cici, NULL, &cube));
    VkMemoryRequirements cmr;
    p_vkGetImageMemoryRequirements(dev, cube, &cmr);
    uint32_t dev_mt = find_mem_type(&mp, cmr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkDeviceMemory cube_mem = VK_NULL_HANDLE;
    VkMemoryAllocateInfo cmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = cmr.size, .memoryTypeIndex = dev_mt };
    CHECK_VK(p_vkAllocateMemory(dev, &cmai, NULL, &cube_mem));
    CHECK_VK(p_vkBindImageMemory(dev, cube, cube_mem, 0));

    VkImageView face_views[6];
    for (uint32_t f = 0; f < 6; ++f) {
        VkImageViewCreateInfo ivci = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = cube, .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, f, 1 },
        };
        CHECK_VK(p_vkCreateImageView(dev, &ivci, NULL, &face_views[f]));
    }

    const float face_colors[6][4] = {
        { 1.0f, 0.0f, 0.0f, 1.0f }, /* face 0: red */
        { 0.0f, 1.0f, 0.0f, 1.0f }, /* face 1: green */
        { 0.0f, 0.0f, 1.0f, 1.0f }, /* face 2: blue */
        { 1.0f, 1.0f, 0.0f, 1.0f }, /* face 3: yellow */
        { 0.0f, 1.0f, 1.0f, 1.0f }, /* face 4: cyan */
        { 1.0f, 0.0f, 1.0f, 1.0f }, /* face 5: magenta */
    };
    const uint8_t exp_rgb[6][4] = {
        {255,0,0,255}, {0,255,0,255}, {0,0,255,255},
        {255,255,0,255}, {0,255,255,255}, {255,0,255,255},
    };

    CHECK_VK(p_vkBeginCommandBuffer(cb, &cbbi));
    VkImageMemoryBarrier cb1 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .image = cube, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6 },
    };
    p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &cb1);

    /* Pass 1: Clear all 6 faces to 6 distinct colors */
    for (uint32_t f = 0; f < 6; ++f) {
        VkRenderingAttachmentInfo att = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = face_views[f], .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        };
        memcpy(att.clearValue.color.float32, face_colors[f], 16);
        VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0,0},{CW,CH}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &att };
        p_vkCmdBeginRendering(cb, &ri);
        p_vkCmdEndRendering(cb);
    }

    /* Pass 2: LOAD_OP_LOAD on all 6 faces (no-op draw) to verify faces 0..5 are preserved! */
    for (uint32_t f = 0; f < 6; ++f) {
        VkRenderingAttachmentInfo att = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = face_views[f], .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        };
        VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0,0},{CW,CH}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &att };
        p_vkCmdBeginRendering(cb, &ri);
        p_vkCmdEndRendering(cb);
    }

    VkImageMemoryBarrier cb2 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .image = cube, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6 },
    };
    p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &cb2);

    VkBufferImageCopy regions[6];
    for (uint32_t f = 0; f < 6; ++f) {
        regions[f] = (VkBufferImageCopy){
            .bufferOffset = f * CW * CH * 4,
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, f, 1 },
            .imageExtent = { CW, CH, 1 },
        };
    }
    p_vkCmdCopyImageToBuffer(cb, cube, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b_dst, 6, regions);
    CHECK_VK(p_vkEndCommandBuffer(cb));
    CHECK_VK(p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(p_vkQueueWaitIdle(q));

    uint8_t *cube_px = (uint8_t *)dst_va;
    int faces_ok = 0;
    for (uint32_t f = 0; f < 6; ++f) {
        uint8_t *p = cube_px + f * CW * CH * 4;
        if (memcmp(p, exp_rgb[f], 4) == 0) faces_ok++;
    }
    printf("[R9 CUBE]   6-face Cubemap LOAD_OP_LOAD preserved: %d/6 faces -> %s\n",
           faces_ok, faces_ok == 6 ? "PASS" : "FAIL");
    if (faces_ok != 6) return 1;

    /* ===== TEST 4: 64 Simultaneous Command Buffers TLS Memory Efficiency ===== */
    long rss_before = read_vmrss_kib();
    VkCommandBuffer cbs[64];
    VkCommandBufferAllocateInfo cb64 = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 64 };
    CHECK_VK(p_vkAllocateCommandBuffers(dev, &cb64, cbs));
    for (int i = 0; i < 64; ++i) {
        CHECK_VK(p_vkBeginCommandBuffer(cbs[i], &cbbi));
        VkRenderingAttachmentInfo att = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = face_views[0], .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        };
        VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0,0},{CW,CH}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &att };
        p_vkCmdBeginRendering(cbs[i], &ri);
        p_vkCmdEndRendering(cbs[i]);
        CHECK_VK(p_vkEndCommandBuffer(cbs[i]));
    }
    long rss_after = read_vmrss_kib();
    long delta_kib = rss_after - rss_before;
    int tls_ok = (delta_kib < 16384); /* Must stay far below 16 MiB (not 35MB * 64!) */
    printf("[R9 TLS64]  64 simultaneous CmdBufs: VmRSS %ld -> %ld KiB (delta=%+ld KiB) -> %s\n",
           rss_before, rss_after, delta_kib, tls_ok ? "PASS" : "FAIL");

    p_vkDestroyDevice(dev, NULL);
    p_vkDestroyInstance(inst, NULL);
    printf("R9 UNIVERSAL VERIFICATION: %s\n", tls_ok ? "ALL PASS" : "FAIL");
    return tls_ok ? 0 : 1;
}
