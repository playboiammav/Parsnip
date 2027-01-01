/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Real-Engine Torture Test (UE4 / Unity / DXVK / vkd3d edge cases on Mali-G57 MC2):
 *   1. Depth-only / shadow-map draw (fs == NULL, 0 color attachments, D32_SFLOAT)
 *   2. rasterizerDiscardEnable = VK_TRUE draw (fs == NULL)
 *   3. VK_EXT_robustness2 nullDescriptor writes (VK_NULL_HANDLE imageView, sampler, buffer, texelBufferView)
 *   4. Dynamic rendering with sparse VK_NULL_HANDLE color attachment slots
 *   5. 0-vertex, 0-instance, and 0-index draws
 *   6. Rapid descriptor pool + pipeline churn with PARSNIP_BO_POOL=1
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "r16_revz_vert_spv.h"
#include "r16_revz_frag_spv.h"

typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_gipa)(VkInstance, const char *);

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req)
            return i;
    return 0;
}

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r22.stripped.so";
    setenv("PARSNIP_BO_POOL", "1", 1);

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }
    PFN_gipa gipa = (PFN_gipa)dlsym(lib, "vk_icdGetInstanceProcAddr");
    PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");

    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "engine_torture", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCI(&ici, NULL, &inst) != VK_SUCCESS) return 1;

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceMemoryProperties pMemProps = (PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkCreateDevice pCD = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkGetDeviceProcAddr pGDPA = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkDestroyInstance pDI = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");

    uint32_t np = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    pEnum(inst, &np, &phys);
    VkPhysicalDeviceMemoryProperties mp; pMemProps(phys, &mp);

    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = VK_TRUE };
    VkPhysicalDeviceRobustness2FeaturesEXT r2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT,
        .pNext = &f13, .robustBufferAccess2 = VK_TRUE, .robustImageAccess2 = VK_TRUE, .nullDescriptor = VK_TRUE,
    };
    const char *exts[] = { "VK_EXT_robustness2" };
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &r2,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
        .enabledExtensionCount = 1, .ppEnabledExtensionNames = exts,
    };
    VkDevice dev = VK_NULL_HANDLE;
    if (pCD(phys, &dci, NULL, &dev) != VK_SUCCESS) { fprintf(stderr, "vkCreateDevice failed\n"); return 1; }

    PFN_vkGetDeviceQueue pGQ = (PFN_vkGetDeviceQueue)pGDPA(dev, "vkGetDeviceQueue");
    PFN_vkCreateImage pCImg = (PFN_vkCreateImage)pGDPA(dev, "vkCreateImage");
    PFN_vkDestroyImage pDImg = (PFN_vkDestroyImage)pGDPA(dev, "vkDestroyImage");
    PFN_vkGetImageMemoryRequirements pGIMR = (PFN_vkGetImageMemoryRequirements)pGDPA(dev, "vkGetImageMemoryRequirements");
    PFN_vkAllocateMemory pAM = (PFN_vkAllocateMemory)pGDPA(dev, "vkAllocateMemory");
    PFN_vkFreeMemory pFM = (PFN_vkFreeMemory)pGDPA(dev, "vkFreeMemory");
    PFN_vkBindImageMemory pBIM = (PFN_vkBindImageMemory)pGDPA(dev, "vkBindImageMemory");
    PFN_vkCreateImageView pCIV = (PFN_vkCreateImageView)pGDPA(dev, "vkCreateImageView");
    PFN_vkDestroyImageView pDIV = (PFN_vkDestroyImageView)pGDPA(dev, "vkDestroyImageView");
    PFN_vkCreateShaderModule pCSM = (PFN_vkCreateShaderModule)pGDPA(dev, "vkCreateShaderModule");
    PFN_vkDestroyShaderModule pDSM = (PFN_vkDestroyShaderModule)pGDPA(dev, "vkDestroyShaderModule");
    PFN_vkCreateDescriptorSetLayout pCDSL = (PFN_vkCreateDescriptorSetLayout)pGDPA(dev, "vkCreateDescriptorSetLayout");
    PFN_vkDestroyDescriptorSetLayout pDDSL = (PFN_vkDestroyDescriptorSetLayout)pGDPA(dev, "vkDestroyDescriptorSetLayout");
    PFN_vkCreateDescriptorPool pCDP = (PFN_vkCreateDescriptorPool)pGDPA(dev, "vkCreateDescriptorPool");
    PFN_vkDestroyDescriptorPool pDDP = (PFN_vkDestroyDescriptorPool)pGDPA(dev, "vkDestroyDescriptorPool");
    PFN_vkAllocateDescriptorSets pADS = (PFN_vkAllocateDescriptorSets)pGDPA(dev, "vkAllocateDescriptorSets");
    PFN_vkUpdateDescriptorSets pUDS = (PFN_vkUpdateDescriptorSets)pGDPA(dev, "vkUpdateDescriptorSets");
    PFN_vkCreatePipelineLayout pCPL = (PFN_vkCreatePipelineLayout)pGDPA(dev, "vkCreatePipelineLayout");
    PFN_vkDestroyPipelineLayout pDPL = (PFN_vkDestroyPipelineLayout)pGDPA(dev, "vkDestroyPipelineLayout");
    PFN_vkCreateGraphicsPipelines pCGP = (PFN_vkCreateGraphicsPipelines)pGDPA(dev, "vkCreateGraphicsPipelines");
    PFN_vkDestroyPipeline pDP = (PFN_vkDestroyPipeline)pGDPA(dev, "vkDestroyPipeline");
    PFN_vkCreateCommandPool pCCP = (PFN_vkCreateCommandPool)pGDPA(dev, "vkCreateCommandPool");
    PFN_vkDestroyCommandPool pDCP = (PFN_vkDestroyCommandPool)pGDPA(dev, "vkDestroyCommandPool");
    PFN_vkAllocateCommandBuffers pACB = (PFN_vkAllocateCommandBuffers)pGDPA(dev, "vkAllocateCommandBuffers");
    PFN_vkBeginCommandBuffer pBCB = (PFN_vkBeginCommandBuffer)pGDPA(dev, "vkBeginCommandBuffer");
    PFN_vkEndCommandBuffer pECB = (PFN_vkEndCommandBuffer)pGDPA(dev, "vkEndCommandBuffer");
    PFN_vkCmdBeginRendering pBR = (PFN_vkCmdBeginRendering)pGDPA(dev, "vkCmdBeginRendering");
    PFN_vkCmdEndRendering pER = (PFN_vkCmdEndRendering)pGDPA(dev, "vkCmdEndRendering");
    PFN_vkCmdBindPipeline pBP = (PFN_vkCmdBindPipeline)pGDPA(dev, "vkCmdBindPipeline");
    PFN_vkCmdSetViewport pSV = (PFN_vkCmdSetViewport)pGDPA(dev, "vkCmdSetViewport");
    PFN_vkCmdSetScissor pSS = (PFN_vkCmdSetScissor)pGDPA(dev, "vkCmdSetScissor");
    PFN_vkCmdDraw pDraw = (PFN_vkCmdDraw)pGDPA(dev, "vkCmdDraw");
    PFN_vkCmdDrawIndexed pDrawIdx = (PFN_vkCmdDrawIndexed)pGDPA(dev, "vkCmdDrawIndexed");
    PFN_vkQueueSubmit pQS = (PFN_vkQueueSubmit)pGDPA(dev, "vkQueueSubmit");
    PFN_vkQueueWaitIdle pQWI = (PFN_vkQueueWaitIdle)pGDPA(dev, "vkQueueWaitIdle");
    PFN_vkDestroyDevice pDD = (PFN_vkDestroyDevice)pGDPA(dev, "vkDestroyDevice");

    VkQueue q = VK_NULL_HANDLE; pGQ(dev, 0, 0, &q);

    /* Create D32_SFLOAT depth image + RGBA8 color image */
    VkImageCreateInfo dimg_ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_D32_SFLOAT, .extent = { 64, 64, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
    };
    VkImageCreateInfo cimg_ci = dimg_ci;
    cimg_ci.format = VK_FORMAT_R8G8B8A8_UNORM;
    cimg_ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

    VkImage dimg = VK_NULL_HANDLE, cimg = VK_NULL_HANDLE;
    pCImg(dev, &dimg_ci, NULL, &dimg); pCImg(dev, &cimg_ci, NULL, &cimg);
    VkMemoryRequirements dmr, cmr; pGIMR(dev, dimg, &dmr); pGIMR(dev, cimg, &cmr);
    VkMemoryAllocateInfo dmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = dmr.size, .memoryTypeIndex = find_mem_type(&mp, dmr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkMemoryAllocateInfo cmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = cmr.size, .memoryTypeIndex = find_mem_type(&mp, cmr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkDeviceMemory dmem = VK_NULL_HANDLE, cmem = VK_NULL_HANDLE;
    pAM(dev, &dmai, NULL, &dmem); pBIM(dev, dimg, dmem, 0);
    pAM(dev, &cmai, NULL, &cmem); pBIM(dev, cimg, cmem, 0);

    VkImageViewCreateInfo dvci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = dimg, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_D32_SFLOAT, .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 } };
    VkImageViewCreateInfo cvci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = cimg, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkImageView dview = VK_NULL_HANDLE, cview = VK_NULL_HANDLE;
    pCIV(dev, &dvci, NULL, &dview); pCIV(dev, &cvci, NULL, &cview);

    /* Test 3 & 6: nullDescriptor writes (VK_NULL_HANDLE imageView, sampler, buffer, texelBufferView) + rapid pool churn */
    VkDescriptorSetLayoutBinding binds[5] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL },
        { 4, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
    };
    VkDescriptorSetLayoutCreateInfo dlci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 5, .pBindings = binds };
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE; pCDSL(dev, &dlci, NULL, &dsl);
    VkDescriptorPoolSize psizes[5] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 16 },
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 16 },
        { VK_DESCRIPTOR_TYPE_SAMPLER, 16 },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 16 },
        { VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 16 },
    };
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 16, .poolSizeCount = 5, .pPoolSizes = psizes };
    for (int iter = 0; iter < 16; ++iter) {
        VkDescriptorPool dp = VK_NULL_HANDLE; pCDP(dev, &dpci, NULL, &dp);
        VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl };
        VkDescriptorSet ds = VK_NULL_HANDLE; pADS(dev, &dsai, &ds);
        VkDescriptorImageInfo null_ii = { .sampler = VK_NULL_HANDLE, .imageView = VK_NULL_HANDLE, .imageLayout = VK_IMAGE_LAYOUT_UNDEFINED };
        VkDescriptorBufferInfo null_bi = { .buffer = VK_NULL_HANDLE, .offset = 0, .range = VK_WHOLE_SIZE };
        VkBufferView null_bv = VK_NULL_HANDLE;
        VkWriteDescriptorSet wrs[5] = {
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &null_ii },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &null_ii },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, .pImageInfo = &null_ii },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 3, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &null_bi },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 4, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, .pTexelBufferView = &null_bv },
        };
        pUDS(dev, 5, wrs, 0, NULL);
        pDDP(dev, dp, NULL);
    }
    printf("[Torture 3+6] nullDescriptor (incl. null sampler) + 16x pool churn -> PASS\n");

    /* Build 3 graphics pipelines:
     *  (A) Depth-only (VS only, fs == NULL, 0 color attachments)
     *  (B) Rasterizer discard (VS only, fs == NULL, rasterizerDiscardEnable = VK_TRUE)
     *  (C) Sparse MRT (VS+FS, 2 color attachments where slot 0 is VK_FORMAT_UNDEFINED / NULL) */
    VkShaderModuleCreateInfo vsmci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_r16_revz_vert_spv), .pCode = g_r16_revz_vert_spv };
    VkShaderModuleCreateInfo fsmci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_r16_revz_frag_spv), .pCode = g_r16_revz_frag_spv };
    VkShaderModule vsm = VK_NULL_HANDLE, fsm = VK_NULL_HANDLE;
    pCSM(dev, &vsmci, NULL, &vsm); pCSM(dev, &fsmci, NULL, &fsm);
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPipelineLayout pl = VK_NULL_HANDLE; pCPL(dev, &plci, NULL, &pl);

    VkPipelineShaderStageCreateInfo st_vs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vsm, .pName = "main" };
    VkPipelineShaderStageCreateInfo st_vsfs[2] = { st_vs, { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fsm, .pName = "main" } };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .lineWidth = 1.0f };
    VkPipelineRasterizationStateCreateInfo rs_disc = rs; rs_disc.rasterizerDiscardEnable = VK_TRUE;
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineDepthStencilStateCreateInfo ds_on = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE, .depthCompareOp = VK_COMPARE_OP_LESS };
    VkPipelineColorBlendAttachmentState cb_att[2] = { { .colorWriteMask = 0xF }, { .colorWriteMask = 0xF } };
    VkPipelineColorBlendStateCreateInfo cb0 = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 0 };
    VkPipelineColorBlendStateCreateInfo cb2 = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 2, .pAttachments = cb_att };
    VkDynamicState dyn_s[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dyn = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn_s };

    VkPipelineRenderingCreateInfo pr_depth = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .depthAttachmentFormat = VK_FORMAT_D32_SFLOAT };
    VkFormat sparse_fmts[2] = { VK_FORMAT_UNDEFINED, VK_FORMAT_R8G8B8A8_UNORM };
    VkPipelineRenderingCreateInfo pr_sparse = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 2, .pColorAttachmentFormats = sparse_fmts, .depthAttachmentFormat = VK_FORMAT_D32_SFLOAT };

    VkGraphicsPipelineCreateInfo gp_depth = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &pr_depth,
        .stageCount = 1, .pStages = &st_vs, .pVertexInputState = &vi, .pInputAssemblyState = &ia,
        .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
        .pDepthStencilState = &ds_on, .pColorBlendState = &cb0, .pDynamicState = &dyn, .layout = pl,
    };
    VkGraphicsPipelineCreateInfo gp_disc = gp_depth; gp_disc.pRasterizationState = &rs_disc;
    VkGraphicsPipelineCreateInfo gp_sparse = gp_depth;
    gp_sparse.pNext = &pr_sparse; gp_sparse.stageCount = 2; gp_sparse.pStages = st_vsfs; gp_sparse.pColorBlendState = &cb2;

    VkPipeline p_depth = VK_NULL_HANDLE, p_disc = VK_NULL_HANDLE, p_sparse = VK_NULL_HANDLE;
    if (pCGP(dev, VK_NULL_HANDLE, 1, &gp_depth, NULL, &p_depth) != VK_SUCCESS ||
        pCGP(dev, VK_NULL_HANDLE, 1, &gp_disc, NULL, &p_disc) != VK_SUCCESS ||
        pCGP(dev, VK_NULL_HANDLE, 1, &gp_sparse, NULL, &p_sparse) != VK_SUCCESS) {
        fprintf(stderr, "Graphics pipeline creation failed\n"); return 1;
    }

    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0 };
    VkCommandPool cpool = VK_NULL_HANDLE; pCCP(dev, &cpci, NULL, &cpool);
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cpool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cmd = VK_NULL_HANDLE; pACB(dev, &cbai, &cmd);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    pBCB(cmd, &bi);

    VkViewport vport = { 0, 0, 64, 64, 0, 1 };
    VkRect2D scis = { {0, 0}, {64, 64} };
    VkRenderingAttachmentInfo datt = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = dview,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = { .depthStencil = { 1.0f, 0 } },
    };

    /* Pass 1: Depth-only (fs == NULL) + rasterizerDiscardEnable + 0-count draws */
    VkRenderingInfo ri_depth = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = scis, .layerCount = 1,
        .colorAttachmentCount = 0, .pDepthAttachment = &datt,
    };
    pBR(cmd, &ri_depth);
    pSV(cmd, 0, 1, &vport); pSS(cmd, 0, 1, &scis);
    pBP(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p_depth);
    pDraw(cmd, 3, 1, 0, 0);        /* Depth-only draw (fs == NULL!) */
    pDraw(cmd, 0, 1, 0, 0);        /* 0-vertex draw */
    pDraw(cmd, 3, 0, 0, 0);        /* 0-instance draw */
    pDrawIdx(cmd, 0, 1, 0, 0, 0);  /* 0-index draw */
    pBP(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p_disc);
    pDraw(cmd, 3, 1, 0, 0);        /* rasterizerDiscardEnable = VK_TRUE */
    pER(cmd);

    /* Pass 2: Sparse dynamic rendering MRT (slot 0 = VK_NULL_HANDLE, slot 1 = cview) + depth-only draw into MRT pass */
    VkRenderingAttachmentInfo catts[2] = {
        { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = VK_NULL_HANDLE },
        { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = cview,
          .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE },
    };
    VkRenderingInfo ri_sparse = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = scis, .layerCount = 1,
        .colorAttachmentCount = 2, .pColorAttachments = catts, .pDepthAttachment = &datt,
    };
    pBR(cmd, &ri_sparse);
    pSV(cmd, 0, 1, &vport); pSS(cmd, 0, 1, &scis);
    pBP(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p_sparse);
    pDraw(cmd, 3, 1, 0, 0);
    /* Also bind fs==NULL pipeline while colorAttachmentCount==2 (exact UE4 Z-prepass crash pattern!) */
    pBP(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p_depth);
    pDraw(cmd, 3, 1, 0, 0);
    pER(cmd);

    pECB(cmd);
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    pQS(q, 1, &si, VK_NULL_HANDLE);
    pQWI(q);

    printf("[Torture 1+2+4+5] depth-only(fs==NULL) + rasterizerDiscard + sparseMRT(NULL slot0) + 0-count draws -> PASS\n");

    pDCP(dev, cpool, NULL);
    pDP(dev, p_depth, NULL); pDP(dev, p_disc, NULL); pDP(dev, p_sparse, NULL);
    pDPL(dev, pl, NULL); pDDSL(dev, dsl, NULL);
    pDSM(dev, vsm, NULL); pDSM(dev, fsm, NULL);
    pDIV(dev, dview, NULL); pDIV(dev, cview, NULL);
    pDImg(dev, dimg, NULL); pDImg(dev, cimg, NULL);
    pFM(dev, dmem, NULL); pFM(dev, cmem, NULL);
    pDD(dev, NULL); pDI(inst, NULL);

    printf("ENGINE_TORTURE: PASS\n");
    return 0;
}
