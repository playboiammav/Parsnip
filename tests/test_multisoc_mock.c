/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Runs the ACTUAL stripped production vulkan.panvk_kbase.so against a simulated
 * /dev/mali0 (via LD_PRELOAD=libmock_mali0.so) to verify instance creation,
 * GPU model identification, Vulkan API version, device creation, and real
 * NIR->Bifrost/Valhall/5th-Gen SPIR-V compute pipeline compilation!
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "r16_sub_chain_spv.h"

typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_gipa)(VkInstance, const char *);

int main(int argc, char **argv) {
    const char *so_path = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_v0.1.0-alpha.1.stripped.so";
    const char *prof = getenv("PARSNIP_MOCK_PROFILE");
    if (!prof) prof = "unknown";

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "[%s] dlopen failed: %s\n", prof, dlerror()); return 1; }
    PFN_gipa gipa = (PFN_gipa)dlsym(lib, "vk_icdGetInstanceProcAddr");
    if (!gipa) { fprintf(stderr, "[%s] no vk_icdGetInstanceProcAddr\n", prof); return 1; }

    PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "mock_test", .apiVersion = VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCI(&ici, NULL, &inst) != VK_SUCCESS) { fprintf(stderr, "[%s] vkCreateInstance failed\n", prof); return 1; }

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties2 pProps2 = (PFN_vkGetPhysicalDeviceProperties2)gipa(inst, "vkGetPhysicalDeviceProperties2");
    PFN_vkEnumerateDeviceExtensionProperties pExts = (PFN_vkEnumerateDeviceExtensionProperties)gipa(inst, "vkEnumerateDeviceExtensionProperties");
    PFN_vkCreateDevice pCD = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkGetDeviceProcAddr pGDPA = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkDestroyInstance pDI = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");

    uint32_t nphys = 1; VkPhysicalDevice phys = VK_NULL_HANDLE;
    if (pEnum(inst, &nphys, &phys) != VK_SUCCESS || nphys < 1) {
        fprintf(stderr, "[%s] no physical device\n", prof); return 1;
    }

    VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    pProps2(phys, &p2);
    uint32_t ecnt = 0; pExts(phys, NULL, &ecnt, NULL);

    uint32_t api_maj = VK_API_VERSION_MAJOR(p2.properties.apiVersion);
    uint32_t api_min = VK_API_VERSION_MINOR(p2.properties.apiVersion);
    uint32_t api_pat = VK_API_VERSION_PATCH(p2.properties.apiVersion);
    int expected_min = (strstr(prof, "kirin_990") || strstr(prof, "amlogic") || strstr(prof, "_v6") || strncmp(prof, "v7", 2) == 0) ? 3 : 4;
    if ((int)api_min != expected_min) {
        fprintf(stderr, "[%s] unexpected apiVersion %u.%u.%u (expected 1.%d)\n", prof, api_maj, api_min, api_pat, expected_min);
        return 1;
    }

    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &qprio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
    VkDevice dev = VK_NULL_HANDLE;
    VkResult dres = pCD(phys, &dci, NULL, &dev);
    if (dres != VK_SUCCESS) {
        fprintf(stderr, "[%s] vkCreateDevice failed: %d\n", prof, dres); return 1;
    }

    PFN_vkCreateDescriptorSetLayout pCDSL = (PFN_vkCreateDescriptorSetLayout)pGDPA(dev, "vkCreateDescriptorSetLayout");
    PFN_vkDestroyDescriptorSetLayout pDDSL = (PFN_vkDestroyDescriptorSetLayout)pGDPA(dev, "vkDestroyDescriptorSetLayout");
    PFN_vkCreatePipelineLayout pCPL = (PFN_vkCreatePipelineLayout)pGDPA(dev, "vkCreatePipelineLayout");
    PFN_vkDestroyPipelineLayout pDPL = (PFN_vkDestroyPipelineLayout)pGDPA(dev, "vkDestroyPipelineLayout");
    PFN_vkCreateShaderModule pCSM = (PFN_vkCreateShaderModule)pGDPA(dev, "vkCreateShaderModule");
    PFN_vkDestroyShaderModule pDSM = (PFN_vkDestroyShaderModule)pGDPA(dev, "vkDestroyShaderModule");
    PFN_vkCreateComputePipelines pCCP = (PFN_vkCreateComputePipelines)pGDPA(dev, "vkCreateComputePipelines");
    PFN_vkDestroyPipeline pDP = (PFN_vkDestroyPipeline)pGDPA(dev, "vkDestroyPipeline");
    PFN_vkDestroyDevice pDD = (PFN_vkDestroyDevice)pGDPA(dev, "vkDestroyDevice");

    VkDescriptorSetLayoutBinding b = { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT };
    VkDescriptorSetLayoutCreateInfo dlci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b };
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE; pCDSL(dev, &dlci, NULL, &dsl);
    VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 4 };
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
    VkPipelineLayout pl = VK_NULL_HANDLE; pCPL(dev, &plci, NULL, &pl);
    VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_r16_sub_chain_spv), .pCode = g_r16_sub_chain_spv };
    VkShaderModule sm = VK_NULL_HANDLE; pCSM(dev, &smci, NULL, &sm);
    VkComputePipelineCreateInfo cpci = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main" },
        .layout = pl
    };
    VkPipeline pipe = VK_NULL_HANDLE;
    VkResult pres = pCCP(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe);
    if (pres != VK_SUCCESS || pipe == VK_NULL_HANDLE) {
        fprintf(stderr, "[%s] vkCreateComputePipelines failed: %d\n", prof, pres); return 1;
    }

    /* Exercise memoryType 1 (DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT) alloc/map/write/unmap */
    PFN_vkAllocateMemory pAlloc = (PFN_vkAllocateMemory)pGDPA(dev, "vkAllocateMemory");
    PFN_vkMapMemory pMap = (PFN_vkMapMemory)pGDPA(dev, "vkMapMemory");
    PFN_vkUnmapMemory pUnmap = (PFN_vkUnmapMemory)pGDPA(dev, "vkUnmapMemory");
    PFN_vkFreeMemory pFree = (PFN_vkFreeMemory)pGDPA(dev, "vkFreeMemory");
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = 2 * 1024 * 1024, .memoryTypeIndex = 1 };
    VkDeviceMemory tmem = VK_NULL_HANDLE;
    if (pAlloc(dev, &mai, NULL, &tmem) != VK_SUCCESS) {
        fprintf(stderr, "[%s] vkAllocateMemory(type 1) failed\n", prof); return 1;
    }
    void *mapped = NULL;
    if (pMap(dev, tmem, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS || !mapped) {
        fprintf(stderr, "[%s] vkMapMemory(type 1) failed\n", prof); return 1;
    }
    memset(mapped, 0xA5, 4096);
    pUnmap(dev, tmem);
    pFree(dev, tmem, NULL);

    int ir_val = -1;
    const char *irf = getenv("PARSNIP_MOCK_IR_FILE");
    if (irf && irf[0]) { FILE *fp = fopen(irf, "r"); if (fp) { fscanf(fp, "%d", &ir_val); fclose(fp); } }

    printf("[MOCK %-8s] GPU=\"%s\" API=%u.%u.%u exts=%u pipeline=COMPILED tiler_ir=%d -> PASS\n",
           prof, p2.properties.deviceName, api_maj, api_min, api_pat, ecnt, ir_val);

    pDP(dev, pipe, NULL);
    pDSM(dev, sm, NULL);
    pDPL(dev, pl, NULL);
    pDDSL(dev, dsl, NULL);
    pDD(dev, NULL);
    pDI(inst, NULL);
    dlclose(lib);
    return 0;
}
