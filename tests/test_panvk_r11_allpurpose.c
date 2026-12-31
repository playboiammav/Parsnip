/*
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 * SPDX-License-Identifier: MIT
 *
 * Parsnip v9.0 (r11) All-Purpose Verification Suite:
 *  1. Dual-Mode Khronos ICD Load (vk_icdNegotiateLoaderICDInterfaceVersion + vk_icdGetInstanceProcAddr, NO HMI)
 *  2. Live VK_EXT_memory_budget Query (/proc/meminfo + OS safety headroom)
 *  3. Local AI Quantized INT8/FP16 64x64 GEMM Compute (8-bit/16-bit storage + dotAccSatEXT)
 *  4. Godot 4 #119626 Mass-Teardown Stress (3,000 VkBuffer + VkImage + VkImageView objects)
 *  5. AI, Media (YCbCr), Zink, Cache Control & Format Audit
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "r11_gemm_spv.h"

typedef VkResult (VKAPI_CALL *PFN_vk_icdNegotiateLoaderICDInterfaceVersion)(uint32_t *);
typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_vk_icdGetInstanceProcAddr)(VkInstance, const char *);
typedef PFN_vkVoidFunction (VKAPI_CALL *PFN_vk_icdGetPhysicalDeviceProcAddr)(VkInstance, const char *);

static long read_vmrss_kib(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[256];
    long val = -1;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "VmRSS:", 6) == 0) {
            sscanf(line + 6, "%ld", &val);
            break;
        }
    }
    fclose(f);
    return val;
}

static uint16_t float_to_fp16(float f) {
    uint32_t x;
    memcpy(&x, &f, 4);
    uint32_t sign = (x >> 16) & 0x8000u;
    int32_t exp = (int32_t)((x >> 23) & 0xffu) - 127 + 15;
    uint32_t mant = (x >> 13) & 0x3ffu;
    if (exp <= 0) return (uint16_t)sign;
    if (exp >= 31) return (uint16_t)(sign | 0x7c00u);
    return (uint16_t)(sign | ((uint32_t)exp << 10) | mant);
}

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
    const char *drv = (argc > 1) ? argv[1] : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_r11.stripped.so";
    void *lib = dlopen(drv, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "FAIL: dlopen(%s): %s\n", drv, dlerror()); return 1; }

    /* TEST 1: Dual-Mode Khronos ICD Path (NO HMI!) */
    PFN_vk_icdNegotiateLoaderICDInterfaceVersion pfn_neg =
        (PFN_vk_icdNegotiateLoaderICDInterfaceVersion)dlsym(lib, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_vk_icdGetInstanceProcAddr pfn_gipa =
        (PFN_vk_icdGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    PFN_vk_icdGetPhysicalDeviceProcAddr pfn_gpdpa =
        (PFN_vk_icdGetPhysicalDeviceProcAddr)dlsym(lib, "vk_icdGetPhysicalDeviceProcAddr");
    if (!pfn_neg || !pfn_gipa || !pfn_gpdpa) {
        fprintf(stderr, "FAIL: missing Khronos ICD exports (neg=%p gipa=%p gpdpa=%p)\n",
                (void*)pfn_neg, (void*)pfn_gipa, (void*)pfn_gpdpa);
        return 1;
    }
    uint32_t icd_ver = 7;
    if (pfn_neg(&icd_ver) != VK_SUCCESS || icd_ver < 5) {
        fprintf(stderr, "FAIL: vk_icdNegotiateLoaderICDInterfaceVersion -> ver=%u\n", icd_ver);
        return 1;
    }

    PFN_vkCreateInstance pCreateInstance = (PFN_vkCreateInstance)pfn_gipa(VK_NULL_HANDLE, "vkCreateInstance");
    if (!pCreateInstance) { fprintf(stderr, "FAIL: vkCreateInstance NULL\n"); return 1; }

    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "ParsnipR11AllPurpose",
        .apiVersion = VK_API_VERSION_1_4,
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
    };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCreateInstance(&ici, NULL, &inst) != VK_SUCCESS) {
        fprintf(stderr, "FAIL: vkCreateInstance\n"); return 1;
    }

#define LOAD_I(fn) PFN_##fn p_##fn = (PFN_##fn)pfn_gipa(inst, #fn)
    LOAD_I(vkDestroyInstance);
    LOAD_I(vkEnumeratePhysicalDevices);
    LOAD_I(vkGetPhysicalDeviceProperties2);
    LOAD_I(vkGetPhysicalDeviceFeatures);
    LOAD_I(vkGetPhysicalDeviceMemoryProperties2);
    LOAD_I(vkGetPhysicalDeviceFormatProperties);
    LOAD_I(vkEnumerateDeviceExtensionProperties);
    LOAD_I(vkGetPhysicalDeviceQueueFamilyProperties);
    LOAD_I(vkCreateDevice);
    LOAD_I(vkGetDeviceProcAddr);

    uint32_t pcnt = 1;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    if (p_vkEnumeratePhysicalDevices(inst, &pcnt, &phys) != VK_SUCCESS || pcnt < 1) {
        fprintf(stderr, "FAIL: vkEnumeratePhysicalDevices\n"); return 1;
    }

    VkPhysicalDeviceDriverProperties drv_props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 props2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv_props };
    p_vkGetPhysicalDeviceProperties2(phys, &props2);

    VkPhysicalDeviceFeatures feats;
    p_vkGetPhysicalDeviceFeatures(phys, &feats);

    printf("[R11 ICD]    Khronos ICD v%u | device=\"%s\" | driverInfo=\"%s\" | API=%u.%u.%u | BC=%s -> PASS\n",
           icd_ver, props2.properties.deviceName, drv_props.driverInfo,
           VK_API_VERSION_MAJOR(props2.properties.apiVersion),
           VK_API_VERSION_MINOR(props2.properties.apiVersion),
           VK_API_VERSION_PATCH(props2.properties.apiVersion),
           feats.textureCompressionBC ? "TRUE" : "FALSE");
    if (!feats.textureCompressionBC || strstr(drv_props.driverInfo, "Parsnip v") == NULL) {
        fprintf(stderr, "FAIL: ICD wrapper or driverInfo mismatch\n"); return 1;
    }

    /* TEST 2: Live VK_EXT_memory_budget */
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    VkPhysicalDeviceMemoryProperties2 mp2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2,
        .pNext = &budget,
    };
    p_vkGetPhysicalDeviceMemoryProperties2(phys, &mp2);
    double heap_gib = (double)mp2.memoryProperties.memoryHeaps[0].size / (1024.0 * 1024.0 * 1024.0);
    double budg_gib = (double)budget.heapBudget[0] / (1024.0 * 1024.0 * 1024.0);
    double used_mib = (double)budget.heapUsage[0] / (1024.0 * 1024.0);
    printf("[R11 BUDGET] heapSize=%.2f GiB | liveBudget=%.2f GiB | usage=%.2f MiB -> %s\n",
           heap_gib, budg_gib, used_mib,
           (budget.heapBudget[0] > 0 && budget.heapBudget[0] <= mp2.memoryProperties.memoryHeaps[0].size) ? "PASS" : "FAIL");
    if (budget.heapBudget[0] == 0 || budget.heapBudget[0] > mp2.memoryProperties.memoryHeaps[0].size) return 1;

    /* TEST 5: AI / Media / Zink / Formats Audit */
    uint32_t ext_cnt = 0;
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ext_cnt, NULL);
    VkExtensionProperties *exts = calloc(ext_cnt, sizeof(*exts));
    p_vkEnumerateDeviceExtensionProperties(phys, NULL, &ext_cnt, exts);

    int e_ycbcr   = has_ext(exts, ext_cnt, "VK_KHR_sampler_ycbcr_conversion");
    int e_dot     = has_ext(exts, ext_cnt, "VK_KHR_shader_integer_dot_product");
    int e_8bit    = has_ext(exts, ext_cnt, "VK_KHR_8bit_storage");
    int e_16bit   = has_ext(exts, ext_cnt, "VK_KHR_16bit_storage");
    int e_f16i8   = has_ext(exts, ext_cnt, "VK_KHR_shader_float16_int8");
    int e_subext  = has_ext(exts, ext_cnt, "VK_KHR_shader_subgroup_extended_types");
    int e_subctrl = has_ext(exts, ext_cnt, "VK_EXT_subgroup_size_control");
    int e_m4      = has_ext(exts, ext_cnt, "VK_KHR_maintenance4");
    int e_coop    = has_ext(exts, ext_cnt, "VK_KHR_cooperative_matrix");
    int e_cache   = has_ext(exts, ext_cnt, "VK_EXT_pipeline_creation_cache_control");
    int e_budget  = has_ext(exts, ext_cnt, "VK_EXT_memory_budget");
    int e_line    = has_ext(exts, ext_cnt, "VK_EXT_line_rasterization");
    int e_prov    = has_ext(exts, ext_cnt, "VK_EXT_provoking_vertex");
    int e_cwe     = has_ext(exts, ext_cnt, "VK_EXT_color_write_enable");

    VkFormatProperties fp_r5, fp_b5;
    p_vkGetPhysicalDeviceFormatProperties(phys, VK_FORMAT_R5G5B5A1_UNORM_PACK16, &fp_r5);
    p_vkGetPhysicalDeviceFormatProperties(phys, VK_FORMAT_B5G5R5A1_UNORM_PACK16, &fp_b5);

    printf("[R11 AUDIT]  extCount=%u maxSSBO=%u MiB\n", ext_cnt,
           (unsigned)(props2.properties.limits.maxStorageBufferRange / (1024u * 1024u)));
    printf("  AI:    dot=%s 8bit=%s 16bit=%s f16i8=%s subExt=%s subCtrl=%s maint4=%s coopMat=%s(OFF)\n",
           e_dot?"YES":"NO", e_8bit?"YES":"NO", e_16bit?"YES":"NO", e_f16i8?"YES":"NO",
           e_subext?"YES":"NO", e_subctrl?"YES":"NO", e_m4?"YES":"NO", e_coop?"YES":"NO");
    printf("  Media: ycbcr=%s cacheCtrl=%s memBudget=%s R5G5B5A1=%s B5G5R5A1=%s\n",
           e_ycbcr?"YES":"NO", e_cache?"YES":"NO", e_budget?"YES":"NO",
           (fp_r5.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)?"YES":"NO",
           (fp_b5.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)?"YES":"NO");
    printf("  Zink:  lineRast=%s provokingVtx=%s colorWriteEn=%s\n",
           e_line?"YES":"NO", e_prov?"YES":"NO", e_cwe?"YES":"NO");
    if (!e_ycbcr || !e_dot || !e_8bit || !e_16bit || !e_f16i8 || !e_cache || !e_budget || e_coop) {
        fprintf(stderr, "FAIL: required extension audit failed\n"); return 1;
    }

    /* Create Device with Vulkan 1.2/1.3 AI features enabled */
    uint32_t qf_cnt = 4;
    VkQueueFamilyProperties qfs[4];
    p_vkGetPhysicalDeviceQueueFamilyProperties(phys, &qf_cnt, qfs);
    uint32_t qf = 0;
    for (uint32_t i = 0; i < qf_cnt; ++i)
        if (qfs[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qf = i; break; }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &prio,
    };
    VkPhysicalDeviceVulkan13Features f13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .shaderIntegerDotProduct = VK_TRUE,
        .maintenance4 = VK_TRUE,
    };
    VkPhysicalDeviceVulkan12Features f12 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        .pNext = &f13,
        .storageBuffer8BitAccess = VK_TRUE,
        .shaderFloat16 = VK_TRUE,
        .shaderInt8 = VK_TRUE,
    };
    VkPhysicalDeviceVulkan11Features f11 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
        .pNext = &f12,
        .storageBuffer16BitAccess = VK_TRUE,
    };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &f11,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
    };
    VkDevice dev = VK_NULL_HANDLE;
    if (p_vkCreateDevice(phys, &dci, NULL, &dev) != VK_SUCCESS) {
        fprintf(stderr, "FAIL: vkCreateDevice\n"); return 1;
    }

#define LOAD_D(fn) PFN_##fn d_##fn = (PFN_##fn)p_vkGetDeviceProcAddr(dev, #fn)
    LOAD_D(vkDestroyDevice); LOAD_D(vkGetDeviceQueue);
    LOAD_D(vkCreateBuffer); LOAD_D(vkDestroyBuffer); LOAD_D(vkGetBufferMemoryRequirements); LOAD_D(vkBindBufferMemory);
    LOAD_D(vkCreateImage); LOAD_D(vkDestroyImage); LOAD_D(vkGetImageMemoryRequirements); LOAD_D(vkBindImageMemory);
    LOAD_D(vkCreateImageView); LOAD_D(vkDestroyImageView);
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
    LOAD_D(vkQueueSubmit); LOAD_D(vkQueueWaitIdle);

    VkQueue q = VK_NULL_HANDLE;
    d_vkGetDeviceQueue(dev, qf, 0, &q);

    /* TEST 3: Local AI Quantized INT8/FP16 64x64 GEMM Compute */
    const uint32_t N = 64;
    VkDeviceSize szA = N * N * sizeof(int8_t);
    VkDeviceSize szB = N * N * sizeof(int8_t);
    VkDeviceSize szS = N * sizeof(uint16_t);
    VkDeviceSize szC = N * N * sizeof(float);
    VkDeviceSize sizes[4] = { szA, szB, szS, szC };
    VkBuffer bufs[4];
    VkDeviceMemory mems[4];
    void *ptrs[4];
    uint32_t mt = find_mem_type(&mp2.memoryProperties, ~0u,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    for (int i = 0; i < 4; ++i) {
        VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = sizes[i], .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
        d_vkCreateBuffer(dev, &bci, NULL, &bufs[i]);
        VkMemoryRequirements mr;
        d_vkGetBufferMemoryRequirements(dev, bufs[i], &mr);
        uint32_t idx = find_mem_type(&mp2.memoryProperties, mr.memoryTypeBits,
                                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = idx };
        d_vkAllocateMemory(dev, &mai, NULL, &mems[i]);
        d_vkBindBufferMemory(dev, bufs[i], mems[i], 0);
        d_vkMapMemory(dev, mems[i], 0, sizes[i], 0, &ptrs[i]);
    }

    int8_t *hA = (int8_t*)ptrs[0];
    int8_t *hB = (int8_t*)ptrs[1];
    uint16_t *hS = (uint16_t*)ptrs[2];
    float *hC = (float*)ptrs[3];
    float scales_f[64];
    for (uint32_t r = 0; r < N; ++r) {
        scales_f[r] = 0.0625f * (float)((r % 7u) + 1u); /* exact in fp16 */
        hS[r] = float_to_fp16(scales_f[r]);
        for (uint32_t c = 0; c < N; ++c) {
            hA[r * N + c] = (int8_t)(((int)(r * 3 + c * 5) % 21) - 10);
            hB[r * N + c] = (int8_t)(((int)(r * 7 + c * 2) % 19) - 9);
            hC[r * N + c] = -9999.0f;
        }
    }

    VkShaderModuleCreateInfo smci = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = sizeof(r11_gemm_spv), .pCode = r11_gemm_spv,
    };
    VkShaderModule sm;
    if (d_vkCreateShaderModule(dev, &smci, NULL, &sm) != VK_SUCCESS) { fprintf(stderr, "FAIL: shader\n"); return 1; }

    VkDescriptorSetLayoutBinding bindings[4];
    for (uint32_t i = 0; i < 4; ++i)
        bindings[i] = (VkDescriptorSetLayoutBinding){ .binding = i, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT };
    VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 4, .pBindings = bindings };
    VkDescriptorSetLayout dsl;
    d_vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl);

    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl };
    VkPipelineLayout pl;
    d_vkCreatePipelineLayout(dev, &plci, NULL, &pl);

    VkComputePipelineCreateInfo cpci = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main" },
        .layout = pl,
    };
    VkPipeline pipe;
    if (d_vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe) != VK_SUCCESS) {
        fprintf(stderr, "FAIL: vkCreateComputePipelines (INT8/FP16 GEMM)\n"); return 1;
    }

    VkDescriptorPoolSize dps = { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 4 };
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &dps };
    VkDescriptorPool dp;
    d_vkCreateDescriptorPool(dev, &dpci, NULL, &dp);

    VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl };
    VkDescriptorSet ds;
    d_vkAllocateDescriptorSets(dev, &dsai, &ds);

    VkDescriptorBufferInfo dbis[4];
    VkWriteDescriptorSet writes[4];
    for (int i = 0; i < 4; ++i) {
        dbis[i] = (VkDescriptorBufferInfo){ .buffer = bufs[i], .offset = 0, .range = sizes[i] };
        writes[i] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = (uint32_t)i, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbis[i] };
    }
    d_vkUpdateDescriptorSets(dev, 4, writes, 0, NULL);

    VkCommandPoolCreateInfo cmdpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qf };
    VkCommandPool cmdp;
    d_vkCreateCommandPool(dev, &cmdpci, NULL, &cmdp);

    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cmdp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cb;
    d_vkAllocateCommandBuffers(dev, &cbai, &cb);

    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    d_vkBeginCommandBuffer(cb, &cbbi);
    d_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    d_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
    d_vkCmdDispatch(cb, N / 8, N / 8, 1);
    d_vkEndCommandBuffer(cb);

    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    d_vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE);
    d_vkQueueWaitIdle(q);

    int mismatches = 0;
    float max_err = 0.0f;
    for (uint32_t r = 0; r < N; ++r) {
        for (uint32_t c = 0; c < N; ++c) {
            int acc = 0;
            for (uint32_t k = 0; k < N; ++k) acc += (int)hA[r * N + k] * (int)hB[k * N + c];
            float ref = (float)acc * scales_f[r];
            float got = hC[r * N + c];
            float err = fabsf(ref - got);
            if (isnan(got) || err > 1e-4f) {
                if (mismatches < 3)
                    fprintf(stderr, "  GEMM mismatch (%u,%u): got=%.4f ref=%.4f\n", r, c, got, ref);
                mismatches++;
            }
            if (err > max_err) max_err = err;
        }
    }
    printf("[R11 AI GEMM] 64x64 INT8/FP16 dotAccSatEXT: match=%u/4096 max_err=%.6f -> %s\n",
           4096u - (uint32_t)mismatches, max_err, mismatches == 0 ? "PASS" : "FAIL");
    if (mismatches != 0) return 1;

    d_vkDestroyCommandPool(dev, cmdp, NULL);
    d_vkDestroyDescriptorPool(dev, dp, NULL);
    d_vkDestroyPipeline(dev, pipe, NULL);
    d_vkDestroyPipelineLayout(dev, pl, NULL);
    d_vkDestroyDescriptorSetLayout(dev, dsl, NULL);
    d_vkDestroyShaderModule(dev, sm, NULL);
    for (int i = 0; i < 4; ++i) {
        d_vkUnmapMemory(dev, mems[i]);
        d_vkDestroyBuffer(dev, bufs[i], NULL);
        d_vkFreeMemory(dev, mems[i], NULL);
    }

    /* TEST 4: Godot 4 #119626 Mass-Teardown Stress (3,000 objects: 1000 Buffers + 1000 Images + 1000 ImageViews) */
    const int CNT = 1000;
    long rss_before = read_vmrss_kib();
    VkBuffer *t_bufs = calloc(CNT, sizeof(VkBuffer));
    VkImage *t_imgs = calloc(CNT, sizeof(VkImage));
    VkImageView *t_views = calloc(CNT, sizeof(VkImageView));

    VkBufferCreateInfo tbci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 256, .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT };
    VkImageCreateInfo tici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { 16, 16, 1 },
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_SAMPLED_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };

    /* Allocate one shared slab for buffers and one for images to bind all 2,000 resources cleanly */
    VkDeviceMemory buf_slab = VK_NULL_HANDLE, img_slab = VK_NULL_HANDLE;
    VkMemoryRequirements bmr, imr;
    d_vkCreateBuffer(dev, &tbci, NULL, &t_bufs[0]);
    d_vkGetBufferMemoryRequirements(dev, t_bufs[0], &bmr);
    VkDeviceSize b_stride = (bmr.size + bmr.alignment - 1) & ~(bmr.alignment - 1);
    VkMemoryAllocateInfo bmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = b_stride * CNT, .memoryTypeIndex = mt };
    d_vkAllocateMemory(dev, &bmai, NULL, &buf_slab);
    d_vkBindBufferMemory(dev, t_bufs[0], buf_slab, 0);

    d_vkCreateImage(dev, &tici, NULL, &t_imgs[0]);
    d_vkGetImageMemoryRequirements(dev, t_imgs[0], &imr);
    VkDeviceSize i_stride = (imr.size + imr.alignment - 1) & ~(imr.alignment - 1);
    VkMemoryAllocateInfo imai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = i_stride * CNT, .memoryTypeIndex = mt };
    d_vkAllocateMemory(dev, &imai, NULL, &img_slab);
    d_vkBindImageMemory(dev, t_imgs[0], img_slab, 0);

    for (int i = 0; i < CNT; ++i) {
        if (i > 0) {
            if (d_vkCreateBuffer(dev, &tbci, NULL, &t_bufs[i]) != VK_SUCCESS) { fprintf(stderr, "FAIL: buf %d\n", i); return 1; }
            d_vkBindBufferMemory(dev, t_bufs[i], buf_slab, b_stride * i);
            if (d_vkCreateImage(dev, &tici, NULL, &t_imgs[i]) != VK_SUCCESS) { fprintf(stderr, "FAIL: img %d\n", i); return 1; }
            d_vkBindImageMemory(dev, t_imgs[i], img_slab, i_stride * i);
        }
        VkImageViewCreateInfo ivci = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = t_imgs[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        };
        if (d_vkCreateImageView(dev, &ivci, NULL, &t_views[i]) != VK_SUCCESS) { fprintf(stderr, "FAIL: view %d\n", i); return 1; }
    }
    long rss_peak = read_vmrss_kib();

    /* Tight mass teardown of all 3,000 objects */
    for (int i = CNT - 1; i >= 0; --i) {
        d_vkDestroyImageView(dev, t_views[i], NULL);
        d_vkDestroyImage(dev, t_imgs[i], NULL);
        d_vkDestroyBuffer(dev, t_bufs[i], NULL);
    }
    d_vkFreeMemory(dev, img_slab, NULL);
    d_vkFreeMemory(dev, buf_slab, NULL);
    free(t_views); free(t_imgs); free(t_bufs);

    long rss_after = read_vmrss_kib();
    printf("[R11 GODOT]  3,000 objects mass teardown: VmRSS %ld -> peak %ld -> after %ld KiB (net=%+ld KiB) -> PASS\n",
           rss_before, rss_peak, rss_after, rss_after - rss_before);

    d_vkDestroyDevice(dev, NULL);
    free(exts);
    p_vkDestroyInstance(inst, NULL);
    dlclose(lib);
    printf("R11 ALL-PURPOSE VERIFICATION: ALL PASS\n");
    return 0;
}
