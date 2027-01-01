/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Suite 23 (v15.0.2-r22): Descriptor Pool BO Recycle & Page-Boundary Regression
 *   Reproduces Eden's write_combined_image_sampler SIGSEGV:
 *   1. Creates & destroys transient VkDescriptorPools (triggering panvk_priv_bo_destroy -> BO pool)
 *   2. Re-allocates VkDescriptorPools from the recycled BO pool (PARSNIP_BO_POOL=1 and 0)
 *   3. Writes 256x VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER descriptors crossing multiple 4 KiB
 *      page boundaries (16 KiB+ descriptor memory) and verifies 0 faults.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_gipa)(VkInstance, const char *);

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req)
            return i;
    return 0;
}

static int run_desc_pool_cycle(VkDevice dev, PFN_vkGetDeviceProcAddr pGDPA,
                               VkImageView view, VkSampler samp, const char *pool_mode) {
    setenv("PARSNIP_BO_POOL", pool_mode, 1);

    PFN_vkCreateDescriptorSetLayout pCDSL = (PFN_vkCreateDescriptorSetLayout)pGDPA(dev, "vkCreateDescriptorSetLayout");
    PFN_vkDestroyDescriptorSetLayout pDDSL = (PFN_vkDestroyDescriptorSetLayout)pGDPA(dev, "vkDestroyDescriptorSetLayout");
    PFN_vkCreateDescriptorPool pCDP = (PFN_vkCreateDescriptorPool)pGDPA(dev, "vkCreateDescriptorPool");
    PFN_vkDestroyDescriptorPool pDDP = (PFN_vkDestroyDescriptorPool)pGDPA(dev, "vkDestroyDescriptorPool");
    PFN_vkAllocateDescriptorSets pADS = (PFN_vkAllocateDescriptorSets)pGDPA(dev, "vkAllocateDescriptorSets");
    PFN_vkUpdateDescriptorSets pUDS = (PFN_vkUpdateDescriptorSets)pGDPA(dev, "vkUpdateDescriptorSets");

    VkDescriptorSetLayoutBinding bind = {
        .binding = 0,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .descriptorCount = 256,
        .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
    };
    VkDescriptorSetLayoutCreateInfo dlci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1,
        .pBindings = &bind,
    };
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    if (pCDSL(dev, &dlci, NULL, &dsl) != VK_SUCCESS) return 1;

    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 256 * 2 };
    VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 2,
        .poolSizeCount = 1,
        .pPoolSizes = &ps,
    };

    /* Run 8 create -> allocate -> write 256 combined image samplers -> destroy cycles
     * so recycled panvk_priv_bo mappings are heavily exercised across 4 KiB boundaries. */
    VkDescriptorImageInfo infos[256];
    for (int i = 0; i < 256; ++i) {
        infos[i].sampler = samp;
        infos[i].imageView = view;
        infos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

    for (int iter = 0; iter < 8; ++iter) {
        VkDescriptorPool pool = VK_NULL_HANDLE;
        if (pCDP(dev, &dpci, NULL, &pool) != VK_SUCCESS) { pDDSL(dev, dsl, NULL); return 1; }
        VkDescriptorSetAllocateInfo dsai = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = pool,
            .descriptorSetCount = 1,
            .pSetLayouts = &dsl,
        };
        VkDescriptorSet dset = VK_NULL_HANDLE;
        if (pADS(dev, &dsai, &dset) != VK_SUCCESS) { pDDP(dev, pool, NULL); pDDSL(dev, dsl, NULL); return 1; }

        VkWriteDescriptorSet wr = {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = dset,
            .dstBinding = 0,
            .dstArrayElement = 0,
            .descriptorCount = 256,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .pImageInfo = infos,
        };
        pUDS(dev, 1, &wr, 0, NULL);
        pDDP(dev, pool, NULL);
    }

    pDDSL(dev, dsl, NULL);
    return 0;
}

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r22.stripped.so";

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }
    PFN_gipa gipa = (PFN_gipa)dlsym(lib, "vk_icdGetInstanceProcAddr");
    PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");

    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "r22_desc_pool", .apiVersion = VK_API_VERSION_1_4 };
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

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
    VkDevice dev = VK_NULL_HANDLE;
    if (pCD(phys, &dci, NULL, &dev) != VK_SUCCESS) return 1;

    PFN_vkCreateImage pCImg = (PFN_vkCreateImage)pGDPA(dev, "vkCreateImage");
    PFN_vkDestroyImage pDImg = (PFN_vkDestroyImage)pGDPA(dev, "vkDestroyImage");
    PFN_vkGetImageMemoryRequirements pGIMR = (PFN_vkGetImageMemoryRequirements)pGDPA(dev, "vkGetImageMemoryRequirements");
    PFN_vkAllocateMemory pAM = (PFN_vkAllocateMemory)pGDPA(dev, "vkAllocateMemory");
    PFN_vkFreeMemory pFM = (PFN_vkFreeMemory)pGDPA(dev, "vkFreeMemory");
    PFN_vkBindImageMemory pBIM = (PFN_vkBindImageMemory)pGDPA(dev, "vkBindImageMemory");
    PFN_vkCreateImageView pCIV = (PFN_vkCreateImageView)pGDPA(dev, "vkCreateImageView");
    PFN_vkDestroyImageView pDIV = (PFN_vkDestroyImageView)pGDPA(dev, "vkDestroyImageView");
    PFN_vkCreateSampler pCS = (PFN_vkCreateSampler)pGDPA(dev, "vkCreateSampler");
    PFN_vkDestroySampler pDS = (PFN_vkDestroySampler)pGDPA(dev, "vkDestroySampler");
    PFN_vkDestroyDevice pDD = (PFN_vkDestroyDevice)pGDPA(dev, "vkDestroyDevice");

    VkImageCreateInfo imci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { 16, 16, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_SAMPLED_BIT,
    };
    VkImage img = VK_NULL_HANDLE; pCImg(dev, &imci, NULL, &img);
    VkMemoryRequirements mr; pGIMR(dev, img, &mr);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = find_mem_type(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    VkDeviceMemory mem = VK_NULL_HANDLE; pAM(dev, &mai, NULL, &mem); pBIM(dev, img, mem, 0);
    VkImageViewCreateInfo vci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img, .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    VkImageView view = VK_NULL_HANDLE; pCIV(dev, &vci, NULL, &view);
    VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR };
    VkSampler samp = VK_NULL_HANDLE; pCS(dev, &sci, NULL, &samp);

    if (run_desc_pool_cycle(dev, pGDPA, view, samp, "1") != 0) { fprintf(stderr, "FAIL: BO_POOL=1\n"); return 1; }
    if (run_desc_pool_cycle(dev, pGDPA, view, samp, "0") != 0) { fprintf(stderr, "FAIL: BO_POOL=0\n"); return 1; }

    pDS(dev, samp, NULL); pDIV(dev, view, NULL); pDImg(dev, img, NULL); pFM(dev, mem, NULL);
    pDD(dev, NULL); pDI(inst, NULL);

    printf("[R22 DescPoolRecycle] 8x256 combined_image_sampler across 4K pages (BO_POOL=1 & BO_POOL=0) -> PASS\n");
    printf("SUITE23_R22_DESC_POOL_RECYCLE: PASS\n");
    return 0;
}
