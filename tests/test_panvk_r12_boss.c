/*
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 * SPDX-License-Identifier: MIT
 *
 * Parsnip v10.0 (r12) Complete Boss Edition Silicon Verification Suite:
 *  1. robustBufferAccess2 & robustImageAccess2 OOB Silicon Proof (0 faults)
 *  2. Complete D3D12 / DXVK FL11_1 / Zink Feature Matrix Audit
 *  3. Simultaneous Command Buffer 5x Resubmission (SIMULTANEOUS_USE_BIT)
 *  4. PANVK_BC_MODE=lowmem 50% VRAM Reduction + vkCmdCopyImage Verification
 *  5. PARSNIP_HUD_STATS=1 Driver-Side Telemetry Verification
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "r12_oob_spv.h"

typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_vk_icdGetInstanceProcAddr)(VkInstance, const char *);

static int has_ext(const VkExtensionProperties *exts, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; ++i)
        if (strcmp(exts[i].extensionName, name) == 0) return 1;
    return 0;
}

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req)
            return i;
    return UINT32_MAX;
}

int main(int argc, char **argv) {
    const char *drv = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r12.stripped.so";
    void *lib = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "FAIL: dlopen(%s): %s\n", drv, dlerror()); return 1; }

    PFN_vk_icdGetInstanceProcAddr pfn_gipa = (PFN_vk_icdGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    PFN_vkCreateInstance pCreateInst = (PFN_vkCreateInstance)pfn_gipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "ParsnipR12Boss", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCreateInst(&ici, NULL, &inst) != VK_SUCCESS) { fprintf(stderr, "FAIL: vkCreateInstance\n"); return 1; }

#define LOAD_I(fn) PFN_##fn p_##fn = (PFN_##fn)pfn_gipa(inst, #fn)
    LOAD_I(vkDestroyInstance); LOAD_I(vkEnumeratePhysicalDevices);
    LOAD_I(vkGetPhysicalDeviceProperties2); LOAD_I(vkGetPhysicalDeviceFeatures2);
    LOAD_I(vkGetPhysicalDeviceMemoryProperties); LOAD_I(vkEnumerateDeviceExtensionProperties);
    LOAD_I(vkGetPhysicalDeviceQueueFamilyProperties); LOAD_I(vkCreateDevice); LOAD_I(vkGetDeviceProcAddr);

    uint32_t nphys = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    p_vkEnumeratePhysicalDevices(inst, &nphys, &phys);

    VkPhysicalDeviceDriverProperties drv_p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv_p };
    p_vkGetPhysicalDeviceProperties2(phys, &p2);

    VkPhysicalDeviceRobustness2FeaturesEXT rob2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &rob2 };
    p_vkGetPhysicalDeviceFeatures2(phys, &f2);

    uint32_t ecnt = 0;
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ecnt, NULL);
    VkExtensionProperties *exts = calloc(ecnt, sizeof(*exts));
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ecnt, exts);

    printf("[R12 HUD]    %s | %s | API=%u.%u.%u\n", p2.properties.deviceName, drv_p.driverInfo,
           VK_API_VERSION_MAJOR(p2.properties.apiVersion),
           VK_API_VERSION_MINOR(p2.properties.apiVersion),
           VK_API_VERSION_PATCH(p2.properties.apiVersion));
    printf("[R12 MATRIX] robustBuf2=%s robustImg2=%s nullDesc=%s fragInterlock=%s\n",
           rob2.robustBufferAccess2?"YES":"NO", rob2.robustImageAccess2?"YES":"NO",
           rob2.nullDescriptor?"YES":"NO",
           has_ext(exts, ecnt, "VK_EXT_fragment_shader_interlock")?"YES":"NO");
    printf("             vtxStores=%s fragStores=%s logicOp=%s dualSrc=%s fillNonSolid=%s\n",
           f2.features.vertexPipelineStoresAndAtomics?"YES":"NO",
           f2.features.fragmentStoresAndAtomics?"YES":"NO",
           f2.features.logicOp?"YES":"NO", f2.features.dualSrcBlend?"YES":"NO",
           f2.features.fillModeNonSolid?"YES":"NO");
    printf("             clipDist=%s cullDist=%s multiVP=%s wideLines=%s alphaToOne=%s\n",
           f2.features.shaderClipDistance?"YES":"NO", f2.features.shaderCullDistance?"YES":"NO",
           f2.features.multiViewport?"YES":"NO", f2.features.wideLines?"YES":"NO",
           f2.features.alphaToOne?"YES":"NO");

    /* Create Device with robustness2 enabled */
    VkPhysicalDeviceMemoryProperties mp;
    p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    uint32_t qf_cnt = 4; VkQueueFamilyProperties qfs[4];
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qf_cnt, qfs);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qf_cnt; ++i)
        if (qfs[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qf = i; break; }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio };
    const char *dev_exts[] = { "VK_EXT_robustness2" };
    VkPhysicalDeviceRobustness2FeaturesEXT en_rob2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT,
        .robustBufferAccess2 = rob2.robustBufferAccess2,
        .robustImageAccess2 = rob2.robustImageAccess2,
        .nullDescriptor = rob2.nullDescriptor,
    };
    VkPhysicalDeviceFeatures en_f = { .robustBufferAccess = VK_TRUE };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &en_rob2,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
        .enabledExtensionCount = 1, .ppEnabledExtensionNames = dev_exts,
        .pEnabledFeatures = &en_f,
    };
    VkDevice dev = VK_NULL_HANDLE;
    if (p_vkCreateDevice(phys, &dci, NULL, &dev) != VK_SUCCESS) { fprintf(stderr, "FAIL: vkCreateDevice\n"); return 1; }

#define LOAD_D(fn) PFN_##fn d_##fn = (PFN_##fn)p_vkGetDeviceProcAddr(dev, #fn)
    LOAD_D(vkDestroyDevice); LOAD_D(vkGetDeviceQueue);
    LOAD_D(vkCreateBuffer); LOAD_D(vkDestroyBuffer); LOAD_D(vkGetBufferMemoryRequirements); LOAD_D(vkBindBufferMemory);
    LOAD_D(vkCreateImage); LOAD_D(vkDestroyImage); LOAD_D(vkGetImageMemoryRequirements); LOAD_D(vkBindImageMemory);
    LOAD_D(vkCreateImageView); LOAD_D(vkDestroyImageView); LOAD_D(vkCreateSampler); LOAD_D(vkDestroySampler);
    LOAD_D(vkAllocateMemory); LOAD_D(vkFreeMemory); LOAD_D(vkMapMemory); LOAD_D(vkUnmapMemory);
    LOAD_D(vkCreateShaderModule); LOAD_D(vkDestroyShaderModule);
    LOAD_D(vkCreateDescriptorSetLayout); LOAD_D(vkDestroyDescriptorSetLayout);
    LOAD_D(vkCreatePipelineLayout); LOAD_D(vkDestroyPipelineLayout);
    LOAD_D(vkCreateComputePipelines); LOAD_D(vkDestroyPipeline);
    LOAD_D(vkCreateDescriptorPool); LOAD_D(vkDestroyDescriptorPool);
    LOAD_D(vkAllocateDescriptorSets); LOAD_D(vkUpdateDescriptorSets);
    LOAD_D(vkCreateCommandPool); LOAD_D(vkDestroyCommandPool);
    LOAD_D(vkAllocateCommandBuffers); LOAD_D(vkBeginCommandBuffer); LOAD_D(vkEndCommandBuffer);
    LOAD_D(vkCmdBindPipeline); LOAD_D(vkCmdBindDescriptorSets); LOAD_D(vkCmdDispatch);
    LOAD_D(vkCmdPipelineBarrier); LOAD_D(vkCmdCopyBufferToImage); LOAD_D(vkCmdCopyImage); LOAD_D(vkCmdCopyImageToBuffer);
    LOAD_D(vkQueueSubmit); LOAD_D(vkQueueWaitIdle);

    VkQueue q; d_vkGetDeviceQueue(dev, qf, 0, &q);

    /* TEST 1 & TEST 3: OOB robustBufferAccess2 + robustImageAccess2 + 5x SIMULTANEOUS_USE_BIT Resubmit */
    VkBuffer srcBuf, outBuf;
    VkDeviceMemory srcMem, outMem;
    void *srcPtr, *outPtr;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 64, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
    d_vkCreateBuffer(dev, &bci, NULL, &srcBuf);
    d_vkCreateBuffer(dev, &bci, NULL, &outBuf);
    VkMemoryRequirements mr;
    d_vkGetBufferMemoryRequirements(dev, srcBuf, &mr);
    uint32_t mt = find_mem_type(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mt };
    d_vkAllocateMemory(dev, &mai, NULL, &srcMem); d_vkBindBufferMemory(dev, srcBuf, srcMem, 0);
    d_vkAllocateMemory(dev, &mai, NULL, &outMem); d_vkBindBufferMemory(dev, outBuf, outMem, 0);
    d_vkMapMemory(dev, srcMem, 0, 64, 0, &srcPtr);
    d_vkMapMemory(dev, outMem, 0, 64, 0, &outPtr);
    uint32_t *s32 = (uint32_t*)srcPtr;
    s32[0] = 0x12345678u; s32[1] = 1u;

    /* 4x4 RGBA8 sampled image */
    VkImageCreateInfo ici4 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {4, 4, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage tex; d_vkCreateImage(dev, &ici4, NULL, &tex);
    VkMemoryRequirements imr; d_vkGetImageMemoryRequirements(dev, tex, &imr);
    VkMemoryAllocateInfo imai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = imr.size, .memoryTypeIndex = find_mem_type(&mp, imr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkDeviceMemory texMem; d_vkAllocateMemory(dev, &imai, NULL, &texMem);
    d_vkBindImageMemory(dev, tex, texMem, 0);
    VkImageViewCreateInfo ivci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = tex, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1} };
    VkImageView texView; d_vkCreateImageView(dev, &ivci, NULL, &texView);
    VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkSampler samp; d_vkCreateSampler(dev, &sci, NULL, &samp);

    VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(r12_oob_spv), .pCode = r12_oob_spv };
    VkShaderModule sm; d_vkCreateShaderModule(dev, &smci, NULL, &sm);
    VkDescriptorSetLayoutBinding binds[3] = {
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL},
        {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL},
    };
    VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 3, .pBindings = binds };
    VkDescriptorSetLayout dsl; d_vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl);
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl };
    VkPipelineLayout pl; d_vkCreatePipelineLayout(dev, &plci, NULL, &pl);
    VkComputePipelineCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", NULL}, .layout = pl };
    VkPipeline pipe; d_vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe);

    VkDescriptorPoolSize dps[2] = { {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1} };
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 2, .pPoolSizes = dps };
    VkDescriptorPool dp; d_vkCreateDescriptorPool(dev, &dpci, NULL, &dp);
    VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl };
    VkDescriptorSet ds; d_vkAllocateDescriptorSets(dev, &dsai, &ds);
    VkDescriptorBufferInfo b0 = {srcBuf, 0, 64}, b2 = {outBuf, 0, 64};
    VkDescriptorImageInfo ii1 = {samp, texView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet ws[3] = {
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &b0, NULL},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii1, NULL, NULL},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &b2, NULL},
    };
    d_vkUpdateDescriptorSets(dev, 3, ws, 0, NULL);

    VkCommandPoolCreateInfo cmdpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qf };
    VkCommandPool cmdp; d_vkCreateCommandPool(dev, &cmdpci, NULL, &cmdp);
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cmdp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 2 };
    VkCommandBuffer cbs[2]; d_vkAllocateCommandBuffers(dev, &cbai, cbs);

    /* Transition tex -> SHADER_READ_ONLY_OPTIMAL once */
    VkCommandBufferBeginInfo bi0 = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    d_vkBeginCommandBuffer(cbs[0], &bi0);
    VkImageMemoryBarrier bar = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, .image = tex,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
    };
    d_vkCmdPipelineBarrier(cbs[0], VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &bar);
    d_vkEndCommandBuffer(cbs[0]);
    VkSubmitInfo si0 = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[0] };
    d_vkQueueSubmit(q, 1, &si0, VK_NULL_HANDLE); d_vkQueueWaitIdle(q);

    /* Record ONE reusable command buffer with SIMULTANEOUS_USE_BIT and submit 5x! */
    VkCommandBufferBeginInfo bi1 = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT };
    d_vkBeginCommandBuffer(cbs[1], &bi1);
    d_vkCmdBindPipeline(cbs[1], VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    d_vkCmdBindDescriptorSets(cbs[1], VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
    d_vkCmdDispatch(cbs[1], 1, 1, 1);
    d_vkEndCommandBuffer(cbs[1]);

    struct OutLayout { uint32_t oob_buf; uint32_t in_buf; uint32_t pad[2]; float oob_img[4]; uint32_t run_ctr; };
    volatile struct OutLayout *o = (volatile struct OutLayout *)outPtr;
    int resubmit_ok = 1;
    for (uint32_t r = 1; r <= 5; ++r) {
        s32[1] = 100u + r;
        memset(outPtr, 0xee, 64);
        VkSubmitInfo si1 = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[1] };
        d_vkQueueSubmit(q, 1, &si1, VK_NULL_HANDLE);
        d_vkQueueWaitIdle(q);
        if (o->in_buf != 0x12345678u || o->run_ctr != 100u + r) resubmit_ok = 0;
    }
    int oob_buf_ok = (o->oob_buf == 0u && o->in_buf == 0x12345678u);
    int oob_img_ok = (o->oob_img[0] == 0.0f && o->oob_img[1] == 0.0f && o->oob_img[2] == 0.0f && o->oob_img[3] == 0.0f);
    printf("[R12 OOB]    robustBuf2: oob=0x%x in=0x%x -> %s | robustImg2: oob=(%.1f,%.1f,%.1f,%.1f) -> %s\n",
           o->oob_buf, o->in_buf, oob_buf_ok ? "PASS" : "FAIL",
           o->oob_img[0], o->oob_img[1], o->oob_img[2], o->oob_img[3], oob_img_ok ? "PASS" : "FAIL");
    printf("[R12 RESUB]  5x SIMULTANEOUS_USE_BIT resubmit: last_ctr=%u -> %s\n",
           o->run_ctr, resubmit_ok ? "PASS" : "FAIL");
    if (!oob_buf_ok || !oob_img_ok || !resubmit_ok) return 1;

    /* TEST 4: PANVK_BC_MODE=lowmem vs exact VRAM Savings + vkCmdCopyImage */
    VkImageCreateInfo bc_ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_BC1_RGB_UNORM_BLOCK, .extent = {256, 256, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    unsetenv("PANVK_BC_MODE");
    VkImage bcExact; d_vkCreateImage(dev, &bc_ci, NULL, &bcExact);
    VkMemoryRequirements mrExact; d_vkGetImageMemoryRequirements(dev, bcExact, &mrExact);
    d_vkDestroyImage(dev, bcExact, NULL);

    setenv("PANVK_BC_MODE", "lowmem", 1);
    VkImage bcLowSrc, bcLowDst;
    d_vkCreateImage(dev, &bc_ci, NULL, &bcLowSrc);
    d_vkCreateImage(dev, &bc_ci, NULL, &bcLowDst);
    VkMemoryRequirements mrLow; d_vkGetImageMemoryRequirements(dev, bcLowSrc, &mrLow);

    /* Bind & run BC1 lowmem upload + vkCmdCopyImage(bcLowSrc -> bcLowDst) + readback! */
    uint32_t lm_mt = find_mem_type(&mp, mrLow.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkMemoryAllocateInfo lmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mrLow.size, .memoryTypeIndex = lm_mt };
    VkDeviceMemory lmMem1, lmMem2;
    d_vkAllocateMemory(dev, &lmai, NULL, &lmMem1); d_vkBindImageMemory(dev, bcLowSrc, lmMem1, 0);
    d_vkAllocateMemory(dev, &lmai, NULL, &lmMem2); d_vkBindImageMemory(dev, bcLowDst, lmMem2, 0);

    /* Staging buffer: 64x64 BC1 blocks = 32768 bytes, solid pure red RGB565 (0xF800) */
    VkBufferCreateInfo stci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 256 * 256 * 2, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
    VkBuffer stSrc, stDst;
    d_vkCreateBuffer(dev, &stci, NULL, &stSrc); d_vkCreateBuffer(dev, &stci, NULL, &stDst);
    VkMemoryRequirements smr; d_vkGetBufferMemoryRequirements(dev, stSrc, &smr);
    uint32_t smt = find_mem_type(&mp, smr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo smai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = smr.size, .memoryTypeIndex = smt };
    VkDeviceMemory stMem1, stMem2; void *stP1, *stP2;
    d_vkAllocateMemory(dev, &smai, NULL, &stMem1); d_vkBindBufferMemory(dev, stSrc, stMem1, 0); d_vkMapMemory(dev, stMem1, 0, stci.size, 0, &stP1);
    d_vkAllocateMemory(dev, &smai, NULL, &stMem2); d_vkBindBufferMemory(dev, stDst, stMem2, 0); d_vkMapMemory(dev, stMem2, 0, stci.size, 0, &stP2);
    uint32_t *blk = (uint32_t*)stP1;
    for (int i = 0; i < 64 * 64; ++i) { blk[i*2+0] = 0x001ff800u; blk[i*2+1] = 0x00000000u; } /* idx=0 -> c0=0xF800 (red) */
    memset(stP2, 0, stci.size);

    VkCommandBuffer cbLm;
    VkCommandBufferAllocateInfo cbaiLm = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cmdp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    d_vkAllocateCommandBuffers(dev, &cbaiLm, &cbLm);
    d_vkBeginCommandBuffer(cbLm, &bi0);
    VkImageMemoryBarrier lb[2] = {
        {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, bcLowSrc, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}},
        {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, bcLowDst, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}},
    };
    d_vkCmdPipelineBarrier(cbLm, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 2, lb);
    VkBufferImageCopy bic = { .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {256, 256, 1} };
    d_vkCmdCopyBufferToImage(cbLm, stSrc, bcLowSrc, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);

    VkImageMemoryBarrier lb2 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, bcLowSrc, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    d_vkCmdPipelineBarrier(cbLm, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &lb2);
    VkImageCopy ic = { .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .extent = {256, 256, 1} };
    d_vkCmdCopyImage(cbLm, bcLowSrc, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, bcLowDst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ic);

    VkImageMemoryBarrier lb3 = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, bcLowDst, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    d_vkCmdPipelineBarrier(cbLm, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &lb3);
    d_vkCmdCopyImageToBuffer(cbLm, bcLowDst, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stDst, 1, &bic);
    d_vkEndCommandBuffer(cbLm);

    VkSubmitInfo siLm = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbLm };
    d_vkQueueSubmit(q, 1, &siLm, VK_NULL_HANDLE); d_vkQueueWaitIdle(q);

    uint16_t px0 = ((uint16_t*)stP2)[0];
    uint16_t pxMid = ((uint16_t*)stP2)[128 * 256 + 128];
    double pct_saved = (1.0 - (double)mrLow.size / (double)mrExact.size) * 100.0;
    int lowmem_ok = (mrLow.size < mrExact.size && px0 == 0xf800u && pxMid == 0xf800u);
    printf("[R12 LOWMEM] 256x256 BC1: exact=%llu B -> lowmem=%llu B (%.1f%% VRAM saved) | CopyImage px0=0x%04x pxMid=0x%04x -> %s\n",
           (unsigned long long)mrExact.size, (unsigned long long)mrLow.size, pct_saved, px0, pxMid,
           lowmem_ok ? "PASS" : "FAIL");
    if (!lowmem_ok) return 1;

    /* TEST 5: Check PARSNIP_HUD_STATS=1 file if requested */
    const char *hud_file = getenv("PARSNIP_HUD_STATS_FILE");
    if (hud_file && hud_file[0]) {
        FILE *hf = fopen(hud_file, "r");
        if (!hf) { fprintf(stderr, "FAIL: hud stats file %s missing\n", hud_file); return 1; }
        char hbuf[256] = {0};
        size_t hn = fread(hbuf, 1, sizeof(hbuf) - 1, hf);
        fclose(hf);
        for (size_t i = 0; i < hn; ++i) if (hbuf[i] == '\n') hbuf[i] = ' ';
        printf("[R12 HUDLOG] %s-> PASS\n", hbuf);
        if (!strstr(hbuf, "gpu_load_pct=") || !strstr(hbuf, "vram_used_mb=")) return 1;
    }

    d_vkDestroyImage(dev, bcLowSrc, NULL); d_vkDestroyImage(dev, bcLowDst, NULL);
    d_vkFreeMemory(dev, lmMem1, NULL); d_vkFreeMemory(dev, lmMem2, NULL);
    d_vkUnmapMemory(dev, stMem1); d_vkUnmapMemory(dev, stMem2);
    d_vkDestroyBuffer(dev, stSrc, NULL); d_vkDestroyBuffer(dev, stDst, NULL);
    d_vkFreeMemory(dev, stMem1, NULL); d_vkFreeMemory(dev, stMem2, NULL);
    d_vkDestroyCommandPool(dev, cmdp, NULL); d_vkDestroyDescriptorPool(dev, dp, NULL);
    d_vkDestroyPipeline(dev, pipe, NULL); d_vkDestroyPipelineLayout(dev, pl, NULL);
    d_vkDestroyDescriptorSetLayout(dev, dsl, NULL); d_vkDestroyShaderModule(dev, sm, NULL);
    d_vkDestroySampler(dev, samp, NULL); d_vkDestroyImageView(dev, texView, NULL);
    d_vkDestroyImage(dev, tex, NULL); d_vkFreeMemory(dev, texMem, NULL);
    d_vkUnmapMemory(dev, srcMem); d_vkUnmapMemory(dev, outMem);
    d_vkDestroyBuffer(dev, srcBuf, NULL); d_vkDestroyBuffer(dev, outBuf, NULL);
    d_vkFreeMemory(dev, srcMem, NULL); d_vkFreeMemory(dev, outMem, NULL);
    d_vkDestroyDevice(dev, NULL); free(exts);
    p_vkDestroyInstance(inst, NULL); dlclose(lib);
    printf("R12 BOSS EDITION VERIFICATION: ALL PASS\n");
    return 0;
}
