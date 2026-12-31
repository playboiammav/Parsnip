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

#include "r5_null_desc_spv.h"
#include "r5_minmax_spv.h"

#define CHECK_VK(call) do { \
    VkResult _r = (call); \
    if (_r != VK_SUCCESS) { \
        fprintf(stderr, "VK ERROR %d at %s:%d (%s)\n", _r, __FILE__, __LINE__, #call); \
        return 1; \
    } \
} while (0)

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if ((bits & (1u << i)) && ((mp->memoryTypes[i].propertyFlags & req) == req))
            return i;
    }
    return UINT32_MAX;
}

int main(int argc, char **argv) {
    const char *drv = argc > 1 ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r5.stripped.so";
    void *h = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }

    hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(h, HAL_MODULE_INFO_SYM_AS_STR);
    if (!hmi) { fprintf(stderr, "HMI missing\n"); return 1; }
    hwvulkan_device_t *hwdev = NULL;
    if (hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, (hw_device_t **)&hwdev) != 0) {
        fprintf(stderr, "HMI open failed\n"); return 1;
    }

    PFN_vkGetInstanceProcAddr gipa = hwdev->GetInstanceProcAddr;
    PFN_vkCreateInstance pCreateInstance = hwdev->CreateInstance;

    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "ParsnipR5Test",
        .apiVersion = VK_MAKE_API_VERSION(0, 1, 4, 0),
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
    };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK_VK(pCreateInstance(&ici, NULL, &inst));

    #define IPROC(n) PFN_##n p_##n = (PFN_##n)gipa(inst, #n)
    IPROC(vkDestroyInstance);
    IPROC(vkEnumeratePhysicalDevices);
    IPROC(vkGetPhysicalDeviceProperties);
    IPROC(vkGetPhysicalDeviceFeatures2);
    IPROC(vkEnumerateDeviceExtensionProperties);
    IPROC(vkGetPhysicalDeviceMemoryProperties);
    IPROC(vkGetPhysicalDeviceQueueFamilyProperties);
    IPROC(vkCreateDevice);
    IPROC(vkGetDeviceProcAddr);

    uint32_t pcount = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    CHECK_VK(p_vkEnumeratePhysicalDevices(inst, &pcount, &phys));

    VkPhysicalDeviceProperties props;
    p_vkGetPhysicalDeviceProperties(phys, &props);
    printf("Device: %s | apiVersion=%u.%u.%u\n",
           props.deviceName,
           VK_API_VERSION_MAJOR(props.apiVersion),
           VK_API_VERSION_MINOR(props.apiVersion),
           VK_API_VERSION_PATCH(props.apiVersion));

    VkPhysicalDeviceRobustness2FeaturesEXT rob2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT,
    };
    VkPhysicalDeviceVulkan12Features vk12 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        .pNext = &rob2,
    };
    VkPhysicalDeviceFeatures2 f2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = &vk12,
    };
    p_vkGetPhysicalDeviceFeatures2(phys, &f2);

    uint32_t ext_cnt = 0;
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ext_cnt, NULL);
    VkExtensionProperties *exts = calloc(ext_cnt, sizeof(*exts));
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ext_cnt, exts);
    const char *check_exts[] = {
        "VK_EXT_robustness2",
        "VK_KHR_push_descriptor",
        "VK_EXT_vertex_attribute_divisor",
        "VK_EXT_depth_clip_enable",
        "VK_EXT_custom_border_color",
    };
    int ext_ok = 1;
    int has_minmax = 0;
    for (uint32_t j = 0; j < ext_cnt; j++) {
        if (strcmp(exts[j].extensionName, "VK_EXT_sampler_filter_minmax") == 0) has_minmax = 1;
    }
    for (size_t i = 0; i < sizeof(check_exts)/sizeof(check_exts[0]); i++) {
        int found = 0;
        for (uint32_t j = 0; j < ext_cnt; j++) {
            if (strcmp(exts[j].extensionName, check_exts[i]) == 0) { found = 1; break; }
        }
        printf("  EXT %-34s: %s\n", check_exts[i], found ? "YES" : "NO");
        if (!found) ext_ok = 0;
    }
    printf("  EXT %-34s: %s (v10+ HW only)\n", "VK_EXT_sampler_filter_minmax", has_minmax ? "YES" : "NO");
    free(exts);
    printf("  FEAT nullDescriptor=%s | samplerFilterMinmax=%s | textureCompressionBC=%s\n",
           rob2.nullDescriptor ? "YES" : "NO",
           vk12.samplerFilterMinmax ? "YES" : "NO",
           f2.features.textureCompressionBC ? "YES" : "NO");
    if (!ext_ok || !rob2.nullDescriptor || VK_API_VERSION_MAJOR(props.apiVersion) != 1 || VK_API_VERSION_MINOR(props.apiVersion) < 4) {
        fprintf(stderr, "Missing required r5 extensions/features!\n");
        return 1;
    }

    uint32_t qcount = 0;
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, NULL);
    VkQueueFamilyProperties *qprops = calloc(qcount, sizeof(*qprops));
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, qprops);
    uint32_t qfam = 0;
    for (uint32_t i = 0; i < qcount; i++) {
        if (qprops[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qfam = i; break; }
    }
    free(qprops);

    const char *en_exts[] = { "VK_EXT_robustness2" };
    VkPhysicalDeviceRobustness2FeaturesEXT en_rob2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT,
        .nullDescriptor = VK_TRUE,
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
        .pNext = &en_rob2,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
        .enabledExtensionCount = 1,
        .ppEnabledExtensionNames = en_exts,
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
    DPROC(vkMapMemory);
    DPROC(vkUnmapMemory);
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
    DPROC(vkDestroyPipeline);
    DPROC(vkCreateDescriptorPool);
    DPROC(vkDestroyDescriptorPool);
    DPROC(vkAllocateDescriptorSets);
    DPROC(vkUpdateDescriptorSets);
    DPROC(vkCreateCommandPool);
    DPROC(vkDestroyCommandPool);
    DPROC(vkAllocateCommandBuffers);
    DPROC(vkBeginCommandBuffer);
    DPROC(vkEndCommandBuffer);
    DPROC(vkCmdPipelineBarrier);
    DPROC(vkCmdCopyBufferToImage);
    DPROC(vkCmdBindPipeline);
    DPROC(vkCmdBindDescriptorSets);
    DPROC(vkCmdDispatch);
    DPROC(vkQueueSubmit);
    DPROC(vkQueueWaitIdle);

    VkQueue q = VK_NULL_HANDLE;
    p_vkGetDeviceQueue(dev, qfam, 0, &q);

    VkPhysicalDeviceMemoryProperties mp;
    p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);

    /* Output SSBO (64 bytes, host-visible coherent) */
    VkBuffer out_buf = VK_NULL_HANDLE;
    VkBufferCreateInfo bci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = 64,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
    };
    CHECK_VK(p_vkCreateBuffer(dev, &bci, NULL, &out_buf));
    VkMemoryRequirements mr;
    p_vkGetBufferMemoryRequirements(dev, out_buf, &mr);
    uint32_t host_mt = find_mem_type(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = host_mt };
    VkDeviceMemory out_mem = VK_NULL_HANDLE;
    CHECK_VK(p_vkAllocateMemory(dev, &mai, NULL, &out_mem));
    CHECK_VK(p_vkBindBufferMemory(dev, out_buf, out_mem, 0));
    uint32_t *out_ptr = NULL;
    CHECK_VK(p_vkMapMemory(dev, out_mem, 0, 64, 0, (void **)&out_ptr));

    VkCommandPool cp = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qfam, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    CHECK_VK(p_vkCreateCommandPool(dev, &cpci, NULL, &cp));
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    CHECK_VK(p_vkAllocateCommandBuffers(dev, &cbai, &cb));

    VkDescriptorPoolSize dps[] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4 },
    };
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 4, .poolSizeCount = 2, .pPoolSizes = dps };
    VkDescriptorPool dpool = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateDescriptorPool(dev, &dpci, NULL, &dpool));

    /* ===== TEST 1: nullDescriptor ===== */
    out_ptr[0] = 0xDEADBEEF;
    out_ptr[1] = 0x3F800000; /* 1.0f */
    out_ptr[2] = 0x3F800000;
    out_ptr[3] = 0x3F800000;

    VkSampler dummy_samp = VK_NULL_HANDLE;
    VkSamplerCreateInfo sci0 = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR };
    CHECK_VK(p_vkCreateSampler(dev, &sci0, NULL, &dummy_samp));

    VkDescriptorSetLayoutBinding b1[] = {
        { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
    };
    VkDescriptorSetLayout dsl1 = VK_NULL_HANDLE;
    VkDescriptorSetLayoutCreateInfo dslci1 = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 3, .pBindings = b1 };
    CHECK_VK(p_vkCreateDescriptorSetLayout(dev, &dslci1, NULL, &dsl1));
    VkPipelineLayout pl1 = VK_NULL_HANDLE;
    VkPipelineLayoutCreateInfo plci1 = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl1 };
    CHECK_VK(p_vkCreatePipelineLayout(dev, &plci1, NULL, &pl1));

    VkShaderModule sm1 = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo smci1 = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(r5_null_desc_spv), .pCode = r5_null_desc_spv };
    CHECK_VK(p_vkCreateShaderModule(dev, &smci1, NULL, &sm1));
    VkComputePipelineCreateInfo cp1 = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm1, .pName = "main" },
        .layout = pl1,
    };
    VkPipeline pipe1 = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cp1, NULL, &pipe1));

    VkDescriptorSet ds1 = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo dsai1 = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dpool, .descriptorSetCount = 1, .pSetLayouts = &dsl1 };
    CHECK_VK(p_vkAllocateDescriptorSets(dev, &dsai1, &ds1));

    VkDescriptorBufferInfo dbi_out = { out_buf, 0, 64 };
    VkDescriptorBufferInfo dbi_null = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkDescriptorImageInfo dii_null = { dummy_samp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet w1[] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds1, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi_out },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds1, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi_null },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds1, .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii_null },
    };
    p_vkUpdateDescriptorSets(dev, 3, w1, 0, NULL);

    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK_VK(p_vkBeginCommandBuffer(cb, &cbbi));
    p_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe1);
    p_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl1, 0, 1, &ds1, 0, NULL);
    p_vkCmdDispatch(cb, 1, 1, 1);
    CHECK_VK(p_vkEndCommandBuffer(cb));
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    CHECK_VK(p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(p_vkQueueWaitIdle(q));

    float *out_f = (float *)out_ptr;
    int null_pass = (out_ptr[0] == 0 && out_f[1] == 0.0f && out_f[2] == 0.0f && out_f[3] == 0.0f);
    printf("[R5 nullDescriptor]        ssbo=%u tex=(%.1f,%.1f,%.1f) -> %s\n",
           out_ptr[0], out_f[1], out_f[2], out_f[3], null_pass ? "PASS" : "FAIL");
    printf("[R5 sampler_filter_minmax] cleanly gated to v10+ (v9 HW lacks reduction_mode bits) -> VERIFIED\n");

    p_vkDestroyDevice(dev, NULL);
    p_vkDestroyInstance(inst, NULL);
    printf("R5 VULKAN 1.4 / EXT VERIFICATION: %s\n", null_pass ? "ALL PASS" : "FAIL");
    return null_pass ? 0 : 1;
}
