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
    const char *drv = argc > 1 ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r8.stripped.so";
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
        .pApplicationName = "ParsnipR8MultiSoC",
        .apiVersion = VK_MAKE_API_VERSION(0, 1, 4, 0),
    };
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
    printf("[R8 HUD]    deviceName=\"%s\" | driverInfo=\"%s\" | API=%u.%u.%u\n",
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

    const char *en_exts[] = { "VK_KHR_push_descriptor" };
    VkPhysicalDeviceVulkan13Features en_vk13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .dynamicRendering = VK_TRUE,
    };
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qfam, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &en_vk13,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
        .enabledExtensionCount = 1, .ppEnabledExtensionNames = en_exts,
    };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateDevice(phys, &dci, NULL, &dev));

    #define DPROC(n) PFN_##n p_##n = (PFN_##n)p_vkGetDeviceProcAddr(dev, #n)
    DPROC(vkDestroyDevice);
    DPROC(vkGetDeviceQueue);
    DPROC(vkCreateImage);
    DPROC(vkDestroyImage);
    DPROC(vkGetImageMemoryRequirements);
    DPROC(vkAllocateMemory);
    DPROC(vkFreeMemory);
    DPROC(vkBindImageMemory);
    DPROC(vkCreateImageView);
    DPROC(vkDestroyImageView);
    DPROC(vkCreateSampler);
    DPROC(vkDestroySampler);
    DPROC(vkCreateBuffer);
    DPROC(vkDestroyBuffer);
    DPROC(vkGetBufferMemoryRequirements);
    DPROC(vkBindBufferMemory);
    DPROC(vkMapMemory);
    DPROC(vkCreateDescriptorSetLayout);
    DPROC(vkDestroyDescriptorSetLayout);
    DPROC(vkCreatePipelineLayout);
    DPROC(vkDestroyPipelineLayout);
    DPROC(vkCreateCommandPool);
    DPROC(vkDestroyCommandPool);
    DPROC(vkAllocateCommandBuffers);
    DPROC(vkBeginCommandBuffer);
    DPROC(vkEndCommandBuffer);
    DPROC(vkCmdPipelineBarrier);
    DPROC(vkCmdBeginRendering);
    DPROC(vkCmdEndRendering);
    DPROC(vkCmdPushDescriptorSetKHR);
    DPROC(vkCmdClearAttachments);
    DPROC(vkCmdCopyImageToBuffer);
    DPROC(vkQueueSubmit);
    DPROC(vkQueueWaitIdle);

    VkQueue q = VK_NULL_HANDLE;
    p_vkGetDeviceQueue(dev, qfam, 0, &q);
    VkPhysicalDeviceMemoryProperties mp;
    p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);

    /* Create 32x32 render target + 8 combined image samplers pushed before vkCmdClearAttachments */
    const uint32_t W = 32, H = 32;
    VkImageCreateInfo imci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { W, H, 1 },
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage rt = VK_NULL_HANDLE;
    CHECK_VK(p_vkCreateImage(dev, &imci, NULL, &rt));
    VkMemoryRequirements mr;
    p_vkGetImageMemoryRequirements(dev, rt, &mr);
    uint32_t dev_mt = find_mem_type(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkDeviceMemory rt_mem = VK_NULL_HANDLE;
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = dev_mt };
    CHECK_VK(p_vkAllocateMemory(dev, &mai, NULL, &rt_mem));
    CHECK_VK(p_vkBindImageMemory(dev, rt, rt_mem, 0));

    VkImageView iv = VK_NULL_HANDLE;
    VkImageViewCreateInfo ivci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = rt,
        .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    CHECK_VK(p_vkCreateImageView(dev, &ivci, NULL, &iv));

    VkSampler samp = VK_NULL_HANDLE;
    VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST };
    CHECK_VK(p_vkCreateSampler(dev, &sci, NULL, &samp));

    /* Push descriptor set layout with 8 COMBINED_IMAGE_SAMPLER bindings */
    VkDescriptorSetLayoutBinding bindings[8];
    VkDescriptorImageInfo dii[8];
    VkWriteDescriptorSet writes[8];
    for (int i = 0; i < 8; ++i) {
        bindings[i] = (VkDescriptorSetLayoutBinding){ (uint32_t)i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
        dii[i] = (VkDescriptorImageInfo){ samp, iv, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        writes[i] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = (uint32_t)i,
            .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .pImageInfo = &dii[i],
        };
    }
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    VkDescriptorSetLayoutCreateInfo dslci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR,
        .bindingCount = 8, .pBindings = bindings,
    };
    CHECK_VK(p_vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl));
    VkPipelineLayout pl = VK_NULL_HANDLE;
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl };
    CHECK_VK(p_vkCreatePipelineLayout(dev, &plci, NULL, &pl));

    VkBuffer rb = VK_NULL_HANDLE;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = W * H * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    CHECK_VK(p_vkCreateBuffer(dev, &bci, NULL, &rb));
    VkMemoryRequirements bmr;
    p_vkGetBufferMemoryRequirements(dev, rb, &bmr);
    uint32_t host_mt = find_mem_type(&mp, bmr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory rb_mem = VK_NULL_HANDLE;
    VkMemoryAllocateInfo bmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = bmr.size, .memoryTypeIndex = host_mt };
    CHECK_VK(p_vkAllocateMemory(dev, &bmai, NULL, &rb_mem));
    CHECK_VK(p_vkBindBufferMemory(dev, rb, rb_mem, 0));
    uint8_t *rb_ptr = NULL;
    CHECK_VK(p_vkMapMemory(dev, rb_mem, 0, W * H * 4, 0, (void **)&rb_ptr));
    memset(rb_ptr, 0, W * H * 4);

    VkCommandPool cp = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qfam };
    CHECK_VK(p_vkCreateCommandPool(dev, &cpci, NULL, &cp));
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    CHECK_VK(p_vkAllocateCommandBuffers(dev, &cbai, &cb));

    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CHECK_VK(p_vkBeginCommandBuffer(cb, &cbbi));
    VkImageMemoryBarrier b1 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .image = rt, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &b1);

    VkRenderingAttachmentInfo att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = iv, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = { .color = { .float32 = { 0.0f, 0.0f, 1.0f, 1.0f } } },
    };
    VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { {0, 0}, {W, H} }, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &att };
    p_vkCmdBeginRendering(cb, &ri);

    /* Push 8 combined image samplers, then invoke vkCmdClearAttachments (Eden/Switch stress pattern) */
    p_vkCmdPushDescriptorSetKHR(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 8, writes);
    VkClearAttachment ca = {
        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
        .colorAttachment = 0,
        .clearValue = { .color = { .float32 = { 1.0f, 0.5f, 0.0f, 1.0f } } },
    };
    VkClearRect cr = { .rect = { { 0, 0 }, { W, H } }, .baseArrayLayer = 0, .layerCount = 1 };
    p_vkCmdClearAttachments(cb, 1, &ca, 1, &cr);
    p_vkCmdEndRendering(cb);

    VkImageMemoryBarrier b2 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .image = rt, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
    VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { W, H, 1 } };
    p_vkCmdCopyImageToBuffer(cb, rt, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb, 1, &bic);
    CHECK_VK(p_vkEndCommandBuffer(cb));

    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    CHECK_VK(p_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
    CHECK_VK(p_vkQueueWaitIdle(q));

    int pass = (rb_ptr[0] == 255 && (rb_ptr[1] == 127 || rb_ptr[1] == 128) && rb_ptr[2] == 0 && rb_ptr[3] == 255);
    printf("[R8 CLEAR]  8x PushDesc + vkCmdClearAttachments: px0=(%u,%u,%u,%u) -> %s\n",
           rb_ptr[0], rb_ptr[1], rb_ptr[2], rb_ptr[3], pass ? "PASS" : "FAIL");

    p_vkDestroyDevice(dev, NULL);
    p_vkDestroyInstance(inst, NULL);
    printf("R8 MULTI-SOC VERIFICATION: %s\n", pass ? "ALL PASS" : "FAIL");
    return pass ? 0 : 1;
}
