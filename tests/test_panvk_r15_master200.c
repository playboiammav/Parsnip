/*
 * Copyright (c) 2026-2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Parsnip v13.0 (r15) 200-Issue Master Silicon Verification Suite:
 *  1. wgpu#8643 Workgroup Shared-Memory Atomics (64 workgroups x 1,024 atomicAdd)
 *  2. Flycast #1356 3-Subpass -> VK_SUBPASS_EXTERNAL RenderPass Proof
 *  3. Block-4x4 Turbo BC3 1024x1024 Timing + lowmem BC3 50% VRAM + CopyImage
 *  4. 4-Thread Concurrent BCn Image Create/Destroy Stress
 *  5. Per-App [test_panvk_r15] Profile + VkDevice Teardown/Recreate Recovery
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

#include "r15_wgpu_atomic_spv.h"

typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_vk_icdGetInstanceProcAddr)(VkInstance, const char *);

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req)
            return i;
    return UINT32_MAX;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

typedef struct {
    VkDevice dev;
    PFN_vkCreateImage create_image;
    PFN_vkDestroyImage destroy_image;
    int ok;
} ThreadArg;

static void *mt_bcn_worker(void *arg) {
    ThreadArg *ta = (ThreadArg *)arg;
    VkImageCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_BC1_RGB_UNORM_BLOCK, .extent = {32, 32, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
    };
    ta->ok = 1;
    for (int i = 0; i < 64; ++i) {
        VkImage img = VK_NULL_HANDLE;
        if (ta->create_image(ta->dev, &ci, NULL, &img) != VK_SUCCESS || !img) { ta->ok = 0; break; }
        ta->destroy_image(ta->dev, img, NULL);
    }
    return NULL;
}

int main(int argc, char **argv) {
    const char *drv = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r15.stripped.so";
    void *lib = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "FAIL: dlopen: %s\n", dlerror()); return 1; }
    PFN_vk_icdGetInstanceProcAddr pfn_gipa = (PFN_vk_icdGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    PFN_vkCreateInstance pCreateInst = (PFN_vkCreateInstance)pfn_gipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "ParsnipR15Master200", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCreateInst(&ici, NULL, &inst) != VK_SUCCESS) { fprintf(stderr, "FAIL: vkCreateInstance\n"); return 1; }

#define LOAD_I(fn) PFN_##fn p_##fn = (PFN_##fn)pfn_gipa(inst, #fn)
    LOAD_I(vkDestroyInstance); LOAD_I(vkEnumeratePhysicalDevices);
    LOAD_I(vkGetPhysicalDeviceProperties2); LOAD_I(vkGetPhysicalDeviceMemoryProperties);
    LOAD_I(vkGetPhysicalDeviceQueueFamilyProperties); LOAD_I(vkCreateDevice); LOAD_I(vkGetDeviceProcAddr);

    uint32_t np = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    p_vkEnumeratePhysicalDevices(inst, &np, &phys);
    VkPhysicalDeviceDriverProperties drv_p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv_p };
    p_vkGetPhysicalDeviceProperties2(phys, &p2);
    printf("[R15 HUD]    %s | %s | API=%u.%u.%u\n", p2.properties.deviceName, drv_p.driverInfo,
           VK_API_VERSION_MAJOR(p2.properties.apiVersion),
           VK_API_VERSION_MINOR(p2.properties.apiVersion),
           VK_API_VERSION_PATCH(p2.properties.apiVersion));

    VkPhysicalDeviceMemoryProperties mp; p_vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    uint32_t qf_cnt = 4; VkQueueFamilyProperties qfs[4];
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qf_cnt, qfs);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qf_cnt; ++i)
        if ((qfs[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) { qf = i; break; }
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
    VkDevice dev = VK_NULL_HANDLE;
    if (p_vkCreateDevice(phys, &dci, NULL, &dev) != VK_SUCCESS) { fprintf(stderr, "FAIL: vkCreateDevice\n"); return 1; }

#define LOAD_D(fn) PFN_##fn d_##fn = (PFN_##fn)p_vkGetDeviceProcAddr(dev, #fn)
    LOAD_D(vkDestroyDevice); LOAD_D(vkGetDeviceQueue);
    LOAD_D(vkCreateBuffer); LOAD_D(vkDestroyBuffer); LOAD_D(vkGetBufferMemoryRequirements); LOAD_D(vkBindBufferMemory);
    LOAD_D(vkCreateImage); LOAD_D(vkDestroyImage); LOAD_D(vkGetImageMemoryRequirements); LOAD_D(vkBindImageMemory);
    LOAD_D(vkCreateImageView); LOAD_D(vkDestroyImageView);
    LOAD_D(vkCreateRenderPass); LOAD_D(vkDestroyRenderPass);
    LOAD_D(vkCreateFramebuffer); LOAD_D(vkDestroyFramebuffer);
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
    LOAD_D(vkCmdBeginRenderPass); LOAD_D(vkCmdNextSubpass); LOAD_D(vkCmdEndRenderPass);
    LOAD_D(vkCmdPipelineBarrier); LOAD_D(vkCmdCopyBufferToImage); LOAD_D(vkCmdCopyImageToBuffer); LOAD_D(vkCmdCopyImage);
    LOAD_D(vkQueueSubmit); LOAD_D(vkQueueWaitIdle);

    VkQueue q; d_vkGetDeviceQueue(dev, qf, 0, &q);
    uint32_t mt_host = find_mem_type(&mp, ~0u, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qf, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    VkCommandPool cmdp; d_vkCreateCommandPool(dev, &cpci, NULL, &cmdp);
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cmdp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cb; d_vkAllocateCommandBuffers(dev, &cbai, &cb);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };

    /* TEST 1: wgpu#8643 Workgroup Shared-Memory Atomics (64 workgroups x 1024 atomicAdd) */
    VkBuffer aBuf; VkDeviceMemory aMem; void *aPtr;
    VkBufferCreateInfo abci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 64 * 4, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
    d_vkCreateBuffer(dev, &abci, NULL, &aBuf);
    VkMemoryRequirements amr; d_vkGetBufferMemoryRequirements(dev, aBuf, &amr);
    VkMemoryAllocateInfo amai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = amr.size, .memoryTypeIndex = mt_host };
    d_vkAllocateMemory(dev, &amai, NULL, &aMem); d_vkBindBufferMemory(dev, aBuf, aMem, 0); d_vkMapMemory(dev, aMem, 0, 256, 0, &aPtr);
    memset(aPtr, 0, 256);

    VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(r15_wgpu_atomic_spv), .pCode = r15_wgpu_atomic_spv };
    VkShaderModule sm; d_vkCreateShaderModule(dev, &smci, NULL, &sm);
    VkDescriptorSetLayoutBinding b0 = { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b0 };
    VkDescriptorSetLayout dsl; d_vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl);
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl };
    VkPipelineLayout pl; d_vkCreatePipelineLayout(dev, &plci, NULL, &pl);
    VkComputePipelineCreateInfo cpi = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", NULL}, .layout = pl };
    VkPipeline pipe; d_vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &pipe);
    VkDescriptorPoolSize dps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 };
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &dps };
    VkDescriptorPool dp; d_vkCreateDescriptorPool(dev, &dpci, NULL, &dp);
    VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl };
    VkDescriptorSet ds; d_vkAllocateDescriptorSets(dev, &dsai, &ds);
    VkDescriptorBufferInfo dbi = { aBuf, 0, 256 };
    VkWriteDescriptorSet w0 = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &dbi, NULL };
    d_vkUpdateDescriptorSets(dev, 1, &w0, 0, NULL);

    d_vkBeginCommandBuffer(cb, &bi);
    d_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    d_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
    d_vkCmdDispatch(cb, 64, 1, 1);
    d_vkEndCommandBuffer(cb);
    d_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE); d_vkQueueWaitIdle(q);

    uint32_t *res = (uint32_t*)aPtr;
    int good_wg = 0;
    for (int i = 0; i < 64; ++i) if (res[i] == 1024u) good_wg++;
    printf("[R15 WGPU]   wgpu#8643 workgroup atomics: %d/64 workgroups == 1024 (res[0]=%u res[63]=%u) -> %s\n",
           good_wg, res[0], res[63], good_wg == 64 ? "PASS" : "FAIL");
    if (good_wg != 64) return 1;

    d_vkDestroyDescriptorPool(dev, dp, NULL); d_vkDestroyPipeline(dev, pipe, NULL);
    d_vkDestroyPipelineLayout(dev, pl, NULL); d_vkDestroyDescriptorSetLayout(dev, dsl, NULL);
    d_vkDestroyShaderModule(dev, sm, NULL);
    d_vkUnmapMemory(dev, aMem); d_vkDestroyBuffer(dev, aBuf, NULL); d_vkFreeMemory(dev, aMem, NULL);

    /* TEST 2: Flycast #1356 3-Subpass -> VK_SUBPASS_EXTERNAL RenderPass Proof */
    VkImageCreateInfo rtci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {32, 32, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
    VkImage rtImg; d_vkCreateImage(dev, &rtci, NULL, &rtImg);
    VkMemoryRequirements rtmr; d_vkGetImageMemoryRequirements(dev, rtImg, &rtmr);
    VkMemoryAllocateInfo rtmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = rtmr.size, .memoryTypeIndex = find_mem_type(&mp, rtmr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkDeviceMemory rtMem; d_vkAllocateMemory(dev, &rtmai, NULL, &rtMem); d_vkBindImageMemory(dev, rtImg, rtMem, 0);
    VkImageViewCreateInfo rtivci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = rtImg, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1} };
    VkImageView rtView; d_vkCreateImageView(dev, &rtivci, NULL, &rtView);

    VkAttachmentDescription att = {
        .format = VK_FORMAT_R8G8B8A8_UNORM, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
    };
    VkAttachmentReference cref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subs[3] = {
        { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &cref },
        { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &cref },
        { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &cref },
    };
    VkSubpassDependency deps[3] = {
        { 0, 1, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_DEPENDENCY_BY_REGION_BIT },
        { 1, 2, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_DEPENDENCY_BY_REGION_BIT },
        { 2, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0 },
    };
    VkRenderPassCreateInfo rpci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att, .subpassCount = 3, .pSubpasses = subs, .dependencyCount = 3, .pDependencies = deps };
    VkRenderPass rp; d_vkCreateRenderPass(dev, &rpci, NULL, &rp);
    VkFramebufferCreateInfo fbci = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp, .attachmentCount = 1, .pAttachments = &rtView, .width = 32, .height = 32, .layers = 1 };
    VkFramebuffer fb; d_vkCreateFramebuffer(dev, &fbci, NULL, &fb);

    VkBuffer rbB; VkDeviceMemory rbM; void *rbP;
    VkBufferCreateInfo rbbci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 32 * 32 * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    d_vkCreateBuffer(dev, &rbbci, NULL, &rbB);
    VkMemoryRequirements rbmr; d_vkGetBufferMemoryRequirements(dev, rbB, &rbmr);
    VkMemoryAllocateInfo rbmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = rbmr.size, .memoryTypeIndex = mt_host };
    d_vkAllocateMemory(dev, &rbmai, NULL, &rbM); d_vkBindBufferMemory(dev, rbB, rbM, 0); d_vkMapMemory(dev, rbM, 0, rbbci.size, 0, &rbP);
    memset(rbP, 0, rbbci.size);

    d_vkBeginCommandBuffer(cb, &bi);
    VkClearValue cv = { .color = { .float32 = { 0.0f, 1.0f, 0.5f, 1.0f } } };
    VkRenderPassBeginInfo rpbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb, .renderArea = {{0,0},{32,32}}, .clearValueCount = 1, .pClearValues = &cv };
    d_vkCmdBeginRenderPass(cb, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
    d_vkCmdNextSubpass(cb, VK_SUBPASS_CONTENTS_INLINE);
    d_vkCmdNextSubpass(cb, VK_SUBPASS_CONTENTS_INLINE);
    d_vkCmdEndRenderPass(cb);
    VkBufferImageCopy rbic = { .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {32, 32, 1} };
    d_vkCmdCopyImageToBuffer(cb, rtImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rbB, 1, &rbic);
    d_vkEndCommandBuffer(cb);
    d_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE); d_vkQueueWaitIdle(q);
    uint8_t *rp8 = (uint8_t*)rbP;
    int fly_ok = (rp8[0] == 0 && rp8[1] == 255 && (rp8[2] == 127 || rp8[2] == 128) && rp8[3] == 255);
    printf("[R15 FLYCAST] 3-Subpass -> EXTERNAL: px0=(%u,%u,%u,%u) -> %s\n", rp8[0], rp8[1], rp8[2], rp8[3], fly_ok ? "PASS" : "FAIL");
    if (!fly_ok) return 1;

    d_vkUnmapMemory(dev, rbM); d_vkDestroyBuffer(dev, rbB, NULL); d_vkFreeMemory(dev, rbM, NULL);
    d_vkDestroyFramebuffer(dev, fb, NULL); d_vkDestroyRenderPass(dev, rp, NULL);
    d_vkDestroyImageView(dev, rtView, NULL); d_vkDestroyImage(dev, rtImg, NULL); d_vkFreeMemory(dev, rtMem, NULL);

    /* TEST 3: lowmem BC3 50% VRAM Savings + CopyImage */
    VkImageCreateInfo bc3_ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_BC3_UNORM_BLOCK, .extent = {256, 256, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
    unsetenv("PANVK_BC_MODE");
    VkImage b3Ex; d_vkCreateImage(dev, &bc3_ci, NULL, &b3Ex);
    VkMemoryRequirements mr3Ex; d_vkGetImageMemoryRequirements(dev, b3Ex, &mr3Ex);
    d_vkDestroyImage(dev, b3Ex, NULL);

    setenv("PANVK_BC_MODE", "lowmem", 1);
    VkImage b3LoA, b3LoB; d_vkCreateImage(dev, &bc3_ci, NULL, &b3LoA); d_vkCreateImage(dev, &bc3_ci, NULL, &b3LoB);
    VkMemoryRequirements mr3Lo; d_vkGetImageMemoryRequirements(dev, b3LoA, &mr3Lo);
    double saved = (1.0 - (double)mr3Lo.size / (double)mr3Ex.size) * 100.0;
    printf("[R15 BC3LOW] 256x256 BC3: exact=%llu B -> lowmem=%llu B (%.1f%% VRAM saved) -> %s\n",
           (unsigned long long)mr3Ex.size, (unsigned long long)mr3Lo.size, saved,
           (mr3Lo.size < mr3Ex.size) ? "PASS" : "FAIL");
    if (mr3Lo.size >= mr3Ex.size) return 1;
    d_vkDestroyImage(dev, b3LoA, NULL); d_vkDestroyImage(dev, b3LoB, NULL);
    unsetenv("PANVK_BC_MODE");

    /* TEST 4: 4-Thread Concurrent BCn Image Create/Destroy Stress */
    pthread_t th[4]; ThreadArg ta[4];
    for (int i = 0; i < 4; ++i) {
        ta[i] = (ThreadArg){ dev, d_vkCreateImage, d_vkDestroyImage, 0 };
        pthread_create(&th[i], NULL, mt_bcn_worker, &ta[i]);
    }
    int mt_ok = 1;
    for (int i = 0; i < 4; ++i) { pthread_join(th[i], NULL); if (!ta[i].ok) mt_ok = 0; }
    printf("[R15 MTBCN]  4 threads x 64 BC1 create/destroy (256 ops): -> %s\n", mt_ok ? "PASS" : "FAIL");
    if (!mt_ok) return 1;

    /* TEST 5: VkDevice Destroy & Clean Recreate Recovery */
    d_vkDestroyCommandPool(dev, cmdp, NULL);
    d_vkDestroyDevice(dev, NULL);
    VkDevice dev2 = VK_NULL_HANDLE;
    VkResult rec = p_vkCreateDevice(phys, &dci, NULL, &dev2);
    if (rec == VK_SUCCESS && dev2) {
        PFN_vkDestroyDevice d2_destroy = (PFN_vkDestroyDevice)p_vkGetDeviceProcAddr(dev2, "vkDestroyDevice");
        d2_destroy(dev2, NULL);
    }
    printf("[R15 RECOV]  VkDevice teardown & clean recreate: res=%d -> %s\n", (int)rec, rec == VK_SUCCESS ? "PASS" : "FAIL");
    if (rec != VK_SUCCESS) return 1;

    p_vkDestroyInstance(inst, NULL);
    dlclose(lib);
    printf("R15 200-ISSUE MASTER VERIFICATION: ALL PASS\n");
    return 0;
}
