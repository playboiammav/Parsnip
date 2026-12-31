/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 */
#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <hardware/hwvulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "tri_vs.h"
#include "tri_fs.h"
#include "quad_vs.h"
#include "quad_fs.h"
#include "bench_spv.h"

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
        if (strncmp(line, "VmRSS:", 6) == 0) {
            sscanf(line + 6, "%ld", &rss);
            break;
        }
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
    const char *drv = argc > 1 ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r6.stripped.so";
    void *h = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }

    hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(h, HAL_MODULE_INFO_SYM_AS_STR);
    if (!hmi) { fprintf(stderr, "HMI missing\n"); return 1; }
    hwvulkan_device_t *hwdev = NULL;
    if (hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, (hw_device_t **)&hwdev) != 0) {
        fprintf(stderr, "HMI open failed\n"); return 1;
    }

    PFN_vkGetInstanceProcAddr gipa = hwdev->GetInstanceProcAddr;
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "ParsnipR6GameReady",
        .apiVersion = VK_MAKE_API_VERSION(0, 1, 4, 0),
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
    };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(hwdev->CreateInstance(&ici, NULL, &inst));

    #define IPROC(n) PFN_##n p_##n = (PFN_##n)gipa(inst, #n)
    IPROC(vkDestroyInstance);
    IPROC(vkEnumeratePhysicalDevices);
    IPROC(vkGetPhysicalDeviceProperties2);
    IPROC(vkGetPhysicalDeviceFeatures2);
    IPROC(vkEnumerateDeviceExtensionProperties);
    IPROC(vkGetPhysicalDeviceMemoryProperties);
    IPROC(vkGetPhysicalDeviceQueueFamilyProperties);
    IPROC(vkCreateDevice);
    IPROC(vkGetDeviceProcAddr);

    uint32_t pcount = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(p_vkEnumeratePhysicalDevices(inst, &pcount, &phys));

    /* 1. HUD Identity, API Version, Cache UUID, 16-bit & MapMemoryPlaced */
    VkPhysicalDeviceDriverProperties drv_props = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES,
    };
    VkPhysicalDeviceProperties2 props2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
        .pNext = &drv_props,
    };
    p_vkGetPhysicalDeviceProperties2(phys, &props2);

    VkPhysicalDeviceVulkan12Features vk12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceVulkan11Features vk11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &vk12 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &vk11 };
    p_vkGetPhysicalDeviceFeatures2(phys, &f2);

    uint32_t ext_cnt = 0;
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ext_cnt, NULL);
    VkExtensionProperties *exts = calloc(ext_cnt, sizeof(*exts));
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ext_cnt, exts);
    int has_placed = 0;
    for (uint32_t i = 0; i < ext_cnt; i++) {
        if (strcmp(exts[i].extensionName, "VK_EXT_map_memory_placed") == 0) has_placed = 1;
    }
    free(exts);

    printf("[R6 HUD]    deviceName=\"%s\" | driverInfo=\"%s\" | API=%u.%u.%u\n",
           props2.properties.deviceName, drv_props.driverInfo,
           VK_API_VERSION_MAJOR(props2.properties.apiVersion),
           VK_API_VERSION_MINOR(props2.properties.apiVersion),
           VK_API_VERSION_PATCH(props2.properties.apiVersion));
    printf("[R6 UUID]   pipelineCacheUUID=%02x%02x%02x%02x%02x%02x%02x%02x\n",
           props2.properties.pipelineCacheUUID[0], props2.properties.pipelineCacheUUID[1],
           props2.properties.pipelineCacheUUID[2], props2.properties.pipelineCacheUUID[3],
           props2.properties.pipelineCacheUUID[4], props2.properties.pipelineCacheUUID[5],
           props2.properties.pipelineCacheUUID[6], props2.properties.pipelineCacheUUID[7]);
    printf("[R6 FEATS]  shaderFloat16=%s shaderInt16=%s storageBuf16=%s mapMemoryPlaced=%s geometryShader=%s tsComputeGfx=%s\n",
           vk12.shaderFloat16 ? "YES" : "NO",
           f2.features.shaderInt16 ? "YES" : "NO",
           vk11.storageBuffer16BitAccess ? "YES" : "NO",
           has_placed ? "YES" : "NO",
           f2.features.geometryShader ? "YES" : "NO",
           props2.properties.limits.timestampComputeAndGraphics ? "YES" : "NO");

    int hud_ok = (strstr(props2.properties.deviceName, "(Parsnip)") != NULL) &&
                 (strstr(drv_props.driverInfo, "Parsnip v4.0-r6") != NULL) &&
                 vk12.shaderFloat16 && f2.features.shaderInt16 && vk11.storageBuffer16BitAccess && has_placed;
    if (!hud_ok) { fprintf(stderr, "HUD/Feature check failed!\n"); return 1; }

    /* Create Device with Dynamic Rendering + Synchronization2 */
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

    VkPhysicalDeviceVulkan13Features en_vk13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .dynamicRendering = VK_TRUE,
        .synchronization2 = VK_TRUE,
    };
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = qfam,
        .queueCount = 1,
        .pQueuePriorities = &prio,
    };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &en_vk13,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
    };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateDevice(phys, &dci, NULL, &dev));

    #define DPROC(n) PFN_##n p_##n = (PFN_##n)p_vkGetDeviceProcAddr(dev, #n)
    DPROC(vkDestroyDevice);
    DPROC(vkGetDeviceQueue);
    DPROC(vkCreateQueryPool);
    DPROC(vkDestroyQueryPool);
    DPROC(vkResetQueryPool);
    DPROC(vkGetQueryPoolResults);
    DPROC(vkCmdWriteTimestamp2);
    DPROC(vkCreateBuffer);
    DPROC(vkDestroyBuffer);
    DPROC(vkGetBufferMemoryRequirements);
    DPROC(vkAllocateMemory);
    DPROC(vkFreeMemory);
    DPROC(vkBindBufferMemory);
    DPROC(vkMapMemory);
    DPROC(vkCreateImage);
    DPROC(vkDestroyImage);
    DPROC(vkGetImageMemoryRequirements);
    DPROC(vkBindImageMemory);
    DPROC(vkCreateImageView);
    DPROC(vkDestroyImageView);
    DPROC(vkCreateSampler);
    DPROC(vkDestroySampler);
    DPROC(vkCreateShaderModule);
    DPROC(vkDestroyShaderModule);
    DPROC(vkCreateDescriptorSetLayout);
    DPROC(vkDestroyDescriptorSetLayout);
    DPROC(vkCreatePipelineLayout);
    DPROC(vkDestroyPipelineLayout);
    DPROC(vkCreateComputePipelines);
    DPROC(vkCreateGraphicsPipelines);
    DPROC(vkDestroyPipeline);
    DPROC(vkCreateDescriptorPool);
    DPROC(vkDestroyDescriptorPool);
    DPROC(vkAllocateDescriptorSets);
    DPROC(vkUpdateDescriptorSets);
    DPROC(vkCreateCommandPool);
    DPROC(vkDestroyCommandPool);
    DPROC(vkResetCommandPool);
    DPROC(vkAllocateCommandBuffers);
    DPROC(vkBeginCommandBuffer);
    DPROC(vkEndCommandBuffer);
    DPROC(vkCmdPipelineBarrier);
    DPROC(vkCmdBindPipeline);
    DPROC(vkCmdBindDescriptorSets);
    DPROC(vkCmdBindIndexBuffer);
    DPROC(vkCmdDispatch);
    DPROC(vkCmdBeginRendering);
    DPROC(vkCmdEndRendering);
    DPROC(vkCmdSetViewport);
    DPROC(vkCmdSetScissor);
    DPROC(vkCmdDraw);
    DPROC(vkCmdDrawIndexed);
    DPROC(vkCmdCopyImageToBuffer);
    DPROC(vkQueueSubmit);
    DPROC(vkQueueWaitIdle);

    VkQueue q = VK_NULL_HANDLE;
    p_vkGetDeviceQueue(dev, qfam, 0, &q);
    VkPhysicalDeviceMemoryProperties mp;
    p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);

    VkCommandPool cp = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo cpci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex = qfam,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
    };
    CHECK_VK(p_vkCreateCommandPool(dev, &cpci, NULL, &cp));
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo cbai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = cp,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    CHECK_VK(p_vkAllocateCommandBuffers(dev, &cbai, &cb));

    /* ===== TEST 1: CmdWriteTimestamp2 ===== */
    VkQueryPool qpool = VK_NULL_HANDLE;
    VkQueryPoolCreateInfo qpci = {
        .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
        .queryType = VK_QUERY_TYPE_TIMESTAMP,
        .queryCount = 2,
    };
    CHECK_VK(p_vkCreateQueryPool(dev, &qpci, NULL, &qpool));
    p_vkResetQueryPool(dev, qpool, 0, 2);

    /* Dummy compute buffer for work between timestamps */
    VkBuffer cbuf = VK_NULL_HANDLE;
    VkBufferCreateInfo cbci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
    CHECK_VK(p_vkCreateBuffer(dev, &cbci, NULL, &cbuf));
    VkMemoryRequirements cmr;
    p_vkGetBufferMemoryRequirements(dev, cbuf, &cmr);
    uint32_t host_mt = find_mem_type(&mp, cmr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo cmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = cmr.size, .memoryTypeIndex = host_mt };
    VkDeviceMemory cmem = VK_NULL_HANDLE;
    CHECK_VK(p_vkAllocateMemory(dev, &cmai, NULL, &cmem));
    CHECK_VK(p_vkBindBufferMemory(dev, cbuf, cmem, 0));

    VkDescriptorSetLayoutBinding cb_b = { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    VkDescriptorSetLayout c_dsl = VK_NULL_HANDLE;
    VkDescriptorSetLayoutCreateInfo c_dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &cb_b };
    CHECK_VK(p_vkCreateDescriptorSetLayout(dev, &c_dslci, NULL, &c_dsl));
    VkPipelineLayout c_pl = VK_NULL_HANDLE;
    VkPipelineLayoutCreateInfo c_plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &c_dsl };
    CHECK_VK(p_vkCreatePipelineLayout(dev, &c_plci, NULL, &c_pl));
    VkShaderModule c_sm = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo c_smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_bench_spv), .pCode = g_bench_spv };
    CHECK_VK(p_vkCreateShaderModule(dev, &c_smci, NULL, &c_sm));
    VkComputePipelineCreateInfo c_pci = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = c_sm, .pName = "main" },
        .layout = c_pl,
    };
    VkPipeline c_pipe = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &c_pci, NULL, &c_pipe));

    VkDescriptorPoolSize dps[] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4 },
    };
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 4, .poolSizeCount = 2, .pPoolSizes = dps };
    VkDescriptorPool dpool = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateDescriptorPool(dev, &dpci, NULL, &dpool));
    VkDescriptorSet c_ds = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo c_dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dpool, .descriptorSetCount = 1, .pSetLayouts = &c_dsl };
    CHECK_VK(p_vkAllocateDescriptorSets(dev, &c_dsai, &c_ds));
    VkDescriptorBufferInfo c_dbi = { cbuf, 0, 4096 };
    VkWriteDescriptorSet c_w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = c_ds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &c_dbi };
    p_vkUpdateDescriptorSets(dev, 1, &c_w, 0, NULL);

    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK_VK(p_vkBeginCommandBuffer(cb, &cbbi));
    p_vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, qpool, 0);
    p_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, c_pipe);
    p_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, c_pl, 0, 1, &c_ds, 0, NULL);
    p_vkCmdDispatch(cb, 16, 1, 1);
    p_vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, qpool, 1);
    CHECK_VK(p_vkEndCommandBuffer(cb));
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    CHECK_VK(p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(p_vkQueueWaitIdle(q));

    uint64_t ts[2] = { 0, 0 };
    CHECK_VK(p_vkGetQueryPoolResults(dev, qpool, 0, 2, sizeof(ts), ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
    int ts_ok = (ts[0] > 0 && ts[1] > ts[0]);
    printf("[R6 TS2]    t0=%llu t1=%llu delta=%llu -> %s\n",
           (unsigned long long)ts[0], (unsigned long long)ts[1],
           (unsigned long long)(ts[1] - ts[0]), ts_ok ? "PASS" : "FAIL");
    if (!ts_ok) return 1;

    /* ===== TEST 2: Draw-to-Draw Render-to-Texture Coherency (Single vkQueueSubmit) ===== */
    const uint32_t W = 64, H = 64;
    VkImageCreateInfo imci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { W, H, 1 },
        .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage imgA = VK_NULL_HANDLE, imgB = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateImage(dev, &imci, NULL, &imgA));
    CHECK_VK(p_vkCreateImage(dev, &imci, NULL, &imgB));
    VkMemoryRequirements mrA, mrB;
    p_vkGetImageMemoryRequirements(dev, imgA, &mrA);
    p_vkGetImageMemoryRequirements(dev, imgB, &mrB);
    uint32_t dev_mt = find_mem_type(&mp, mrA.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkDeviceMemory memA = VK_NULL_HANDLE, memB = VK_NULL_HANDLE;
    VkMemoryAllocateInfo maiA = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mrA.size, .memoryTypeIndex = dev_mt };
    VkMemoryAllocateInfo maiB = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mrB.size, .memoryTypeIndex = dev_mt };
    CHECK_VK(p_vkAllocateMemory(dev, &maiA, NULL, &memA));
    CHECK_VK(p_vkAllocateMemory(dev, &maiB, NULL, &memB));
    CHECK_VK(p_vkBindImageMemory(dev, imgA, memA, 0));
    CHECK_VK(p_vkBindImageMemory(dev, imgB, memB, 0));

    VkImageViewCreateInfo ivci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = imgA, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    VkImageView viewA = VK_NULL_HANDLE, viewB = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateImageView(dev, &ivci, NULL, &viewA));
    ivci.image = imgB;
    CHECK_VK(p_vkCreateImageView(dev, &ivci, NULL, &viewB));

    /* Pass 1 Pipeline: Red triangle over blue clear into imgA */
    VkShaderModule sm_tvs, sm_tfs, sm_qvs, sm_qfs;
    VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    smci.codeSize = sizeof(g_tri_vs_spv); smci.pCode = g_tri_vs_spv; CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &sm_tvs));
    smci.codeSize = sizeof(g_tri_fs_spv); smci.pCode = g_tri_fs_spv; CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &sm_tfs));
    smci.codeSize = sizeof(g_quad_vs_spv); smci.pCode = g_quad_vs_spv; CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &sm_qvs));
    smci.codeSize = sizeof(g_quad_fs_spv); smci.pCode = g_quad_fs_spv; CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &sm_qfs));

    VkPipelineLayout pl_tri = VK_NULL_HANDLE;
    VkPipelineLayoutCreateInfo plci_empty = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    CHECK_VK(p_vkCreatePipelineLayout(dev, &plci_empty, NULL, &pl_tri));

    VkDescriptorSetLayoutBinding q_b = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayout q_dsl = VK_NULL_HANDLE;
    VkDescriptorSetLayoutCreateInfo q_dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &q_b };
    CHECK_VK(p_vkCreateDescriptorSetLayout(dev, &q_dslci, NULL, &q_dsl));
    VkPipelineLayout pl_quad = VK_NULL_HANDLE;
    VkPipelineLayoutCreateInfo plci_q = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &q_dsl };
    CHECK_VK(p_vkCreatePipelineLayout(dev, &plci_q, NULL, &pl_quad));

    VkFormat col_fmt = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo prci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &col_fmt };
    VkPipelineVertexInputStateCreateInfo pvi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo pia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo pvp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo prs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo pms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState pcba = { .colorWriteMask = 0xF };
    VkPipelineColorBlendStateCreateInfo pcb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &pcba };
    VkDynamicState dyn_s[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo pdyn = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn_s };

    VkPipelineShaderStageCreateInfo st_tri[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = sm_tvs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = sm_tfs, .pName = "main" },
    };
    VkGraphicsPipelineCreateInfo gpci = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &prci,
        .stageCount = 2, .pStages = st_tri,
        .pVertexInputState = &pvi, .pInputAssemblyState = &pia, .pViewportState = &pvp,
        .pRasterizationState = &prs, .pMultisampleState = &pms, .pColorBlendState = &pcb,
        .pDynamicState = &pdyn, .layout = pl_tri,
    };
    VkPipeline pipe_tri = VK_NULL_HANDLE, pipe_quad = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe_tri));

    VkPipelineShaderStageCreateInfo st_quad[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = sm_qvs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = sm_qfs, .pName = "main" },
    };
    gpci.pStages = st_quad; gpci.layout = pl_quad;
    CHECK_VK(p_vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe_quad));

    VkSampler samp = VK_NULL_HANDLE;
    VkSamplerCreateInfo sci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
    };
    CHECK_VK(p_vkCreateSampler(dev, &sci, NULL, &samp));

    VkDescriptorSet q_ds = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo q_dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dpool, .descriptorSetCount = 1, .pSetLayouts = &q_dsl };
    CHECK_VK(p_vkAllocateDescriptorSets(dev, &q_dsai, &q_ds));
    VkDescriptorImageInfo q_dii = { samp, viewA, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet q_w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = q_ds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &q_dii };
    p_vkUpdateDescriptorSets(dev, 1, &q_w, 0, NULL);

    /* Index buffer + readback buffer */
    VkBuffer idx_buf = VK_NULL_HANDLE, rb_buf = VK_NULL_HANDLE;
    VkBufferCreateInfo ibci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 64, .usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT };
    VkBufferCreateInfo rbci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = W * H * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    CHECK_VK(p_vkCreateBuffer(dev, &ibci, NULL, &idx_buf));
    CHECK_VK(p_vkCreateBuffer(dev, &rbci, NULL, &rb_buf));
    VkMemoryRequirements imr, rbmr;
    p_vkGetBufferMemoryRequirements(dev, idx_buf, &imr);
    p_vkGetBufferMemoryRequirements(dev, rb_buf, &rbmr);
    VkDeviceMemory idx_mem, rb_mem;
    VkMemoryAllocateInfo imai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = imr.size, .memoryTypeIndex = host_mt };
    VkMemoryAllocateInfo rbmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = rbmr.size, .memoryTypeIndex = host_mt };
    CHECK_VK(p_vkAllocateMemory(dev, &imai, NULL, &idx_mem));
    CHECK_VK(p_vkAllocateMemory(dev, &rbmai, NULL, &rb_mem));
    CHECK_VK(p_vkBindBufferMemory(dev, idx_buf, idx_mem, 0));
    CHECK_VK(p_vkBindBufferMemory(dev, rb_buf, rb_mem, 0));
    uint16_t *idx_ptr = NULL;
    CHECK_VK(p_vkMapMemory(dev, idx_mem, 0, 64, 0, (void **)&idx_ptr));
    const uint16_t quad_idx[6] = { 0, 1, 2, 0, 2, 3 };
    memcpy(idx_ptr, quad_idx, sizeof(quad_idx));
    uint8_t *rb_ptr = NULL;
    CHECK_VK(p_vkMapMemory(dev, rb_mem, 0, W * H * 4, 0, (void **)&rb_ptr));
    memset(rb_ptr, 0, W * H * 4);

    /* Single command buffer: Pass 1 (draw tri to imgA) -> Barrier -> Pass 2 (sample imgA to imgB) -> Copy imgB to rb_buf */
    CHECK_VK(p_vkBeginCommandBuffer(cb, &cbbi));
    VkImageMemoryBarrier b_init[2] = {
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          .image = imgA, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } },
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          .image = imgB, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } },
    };
    p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 2, b_init);

    VkViewport vp = { 0, 0, (float)W, (float)H, 0.0f, 1.0f };
    VkRect2D sc = { { 0, 0 }, { W, H } };
    VkRenderingAttachmentInfo attA = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = viewA, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = { .color = { .float32 = { 0.0f, 0.0f, 1.0f, 1.0f } } },
    };
    VkRenderingInfo riA = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = sc, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &attA };
    p_vkCmdBeginRendering(cb, &riA);
    p_vkCmdSetViewport(cb, 0, 1, &vp);
    p_vkCmdSetScissor(cb, 0, 1, &sc);
    p_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_tri);
    p_vkCmdDraw(cb, 3, 1, 0, 0);
    p_vkCmdEndRendering(cb);

    /* Draw-to-Draw Coherency Barrier: COLOR_ATTACHMENT_WRITE -> SHADER_READ */
    VkImageMemoryBarrier b_rtt = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .image = imgA, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b_rtt);

    VkRenderingAttachmentInfo attB = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = viewB, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = { .color = { .float32 = { 0.0f, 1.0f, 0.0f, 1.0f } } },
    };
    VkRenderingInfo riB = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = sc, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &attB };
    p_vkCmdBeginRendering(cb, &riB);
    p_vkCmdSetViewport(cb, 0, 1, &vp);
    p_vkCmdSetScissor(cb, 0, 1, &sc);
    p_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_quad);
    p_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pl_quad, 0, 1, &q_ds, 0, NULL);
    p_vkCmdBindIndexBuffer(cb, idx_buf, 0, VK_INDEX_TYPE_UINT16);
    p_vkCmdDrawIndexed(cb, 6, 1, 0, 0, 0);
    p_vkCmdEndRendering(cb);

    VkImageMemoryBarrier b_rb = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .image = imgB, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b_rb);
    VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { W, H, 1 } };
    p_vkCmdCopyImageToBuffer(cb, imgB, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb_buf, 1, &bic);
    CHECK_VK(p_vkEndCommandBuffer(cb));

    CHECK_VK(p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(p_vkQueueWaitIdle(q));

    int r_cnt = 0, b_cnt = 0, other_cnt = 0;
    for (uint32_t i = 0; i < W * H; i++) {
        uint8_t *p = rb_ptr + i * 4;
        if (p[0] == 255 && p[1] == 0 && p[2] == 0 && p[3] == 255) r_cnt++;
        else if (p[0] == 0 && p[1] == 0 && p[2] == 255 && p[3] == 255) b_cnt++;
        else other_cnt++;
    }
    int rtt_ok = (r_cnt > 400 && b_cnt > 2500 && other_cnt == 0);
    printf("[R6 RTT]    single-submit Pass1->Barrier->Pass2: red=%d blue=%d other=%d -> %s\n",
           r_cnt, b_cnt, other_cnt, rtt_ok ? "PASS" : "FAIL");
    if (!rtt_ok) return 1;

    /* ===== TEST 3: OOM / Command Pool Reset Auto-Trim Stress (200 iterations) ===== */
    /* Warmup 5 iterations */
    for (int it = 0; it < 205; it++) {
        if (it == 5) { /* baseline after warmup */ }
        CHECK_VK(p_vkResetCommandPool(dev, cp, 0));
        CHECK_VK(p_vkBeginCommandBuffer(cb, &cbbi));
        VkImageMemoryBarrier ba = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .image = imgA, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        };
        p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &ba);
        p_vkCmdBeginRendering(cb, &riA);
        p_vkCmdSetViewport(cb, 0, 1, &vp);
        p_vkCmdSetScissor(cb, 0, 1, &sc);
        p_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_tri);
        p_vkCmdDraw(cb, 3, 1, 0, 0);
        p_vkCmdEndRendering(cb);
        CHECK_VK(p_vkEndCommandBuffer(cb));
        CHECK_VK(p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
        CHECK_VK(p_vkQueueWaitIdle(q));
    }
    long rss_mid = read_vmrss_kib();
    for (int it = 0; it < 200; it++) {
        CHECK_VK(p_vkResetCommandPool(dev, cp, 0));
        CHECK_VK(p_vkBeginCommandBuffer(cb, &cbbi));
        VkImageMemoryBarrier ba = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .image = imgA, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        };
        p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &ba);
        p_vkCmdBeginRendering(cb, &riA);
        p_vkCmdSetViewport(cb, 0, 1, &vp);
        p_vkCmdSetScissor(cb, 0, 1, &sc);
        p_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_tri);
        p_vkCmdDraw(cb, 3, 1, 0, 0);
        p_vkCmdEndRendering(cb);
        CHECK_VK(p_vkEndCommandBuffer(cb));
        CHECK_VK(p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
        CHECK_VK(p_vkQueueWaitIdle(q));
    }
    long rss_end = read_vmrss_kib();
    long delta = rss_end - rss_mid;
    int oom_ok = (delta <= 256);
    printf("[R6 OOM]    200x ResetCommandPool(0) + DynamicRendering: VmRSS %ld -> %ld KiB (delta=%+ld KiB) -> %s\n",
           rss_mid, rss_end, delta, oom_ok ? "PASS" : "FAIL");

    p_vkDestroyDevice(dev, NULL);
    p_vkDestroyInstance(inst, NULL);
    printf("R6 GAME-READY VERIFICATION: %s\n", oom_ok ? "ALL PASS" : "FAIL");
    return oom_ok ? 0 : 1;
}
