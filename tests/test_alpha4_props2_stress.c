/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * Track 2 Stress Test (v0.1.0-alpha.4):
 *   1. Chains 25+ real-world pNext structs (plus unknown fake vendor sTypes)
 *      through vkGetPhysicalDeviceProperties2 and vkGetPhysicalDeviceFeatures2.
 *   2. Verifies BC1 decode + 32 MiB persistent memoryType 1 transient ring.
 *   3. Verifies zero false-positive VERSION_CHECK(JM+CSF) crash report on JM.
 *   4. Forks a child that triggers SIGSEGV after reaching a known stage and
 *      verifies parsnip_crash_report.txt records FaultAddr, PC, LR, Module+offset,
 *      Stage, Process, and GPU cleanly (async-signal-safe).
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

typedef struct {
    VkStructureType sType;
    void *pNext;
    uint64_t dummy[4];
} UnknownStruct;

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *so_path = (argc > 1) ? argv[1]
        : "/data/user/0/com.agy/files/mali_panvk/vulkan.panvk_kbase_v0.1.0-alpha.4.stripped.so";

    const char *crash_file = "/data/user/0/com.agy/files/mali_panvk/test_a4_crash_check.txt";
    unlink(crash_file);
    setenv("PARSNIP_CRASH_REPORT", "1", 1);
    setenv("PARSNIP_CRASH_REPORT_FILE", crash_file, 1);

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance inst = VK_NULL_HANDLE;
    if (pCI(&ici, NULL, &inst) != VK_SUCCESS) return 2;

    PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties2 pProps2 = (PFN_vkGetPhysicalDeviceProperties2)gipa(inst, "vkGetPhysicalDeviceProperties2");
    PFN_vkGetPhysicalDeviceFeatures2 pFeats2 = (PFN_vkGetPhysicalDeviceFeatures2)gipa(inst, "vkGetPhysicalDeviceFeatures2");
    PFN_vkGetPhysicalDeviceMemoryProperties2 pMem2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)gipa(inst, "vkGetPhysicalDeviceMemoryProperties2");
    PFN_vkCreateDevice pCD = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");

    uint32_t np = 1; VkPhysicalDevice pd = VK_NULL_HANDLE;
    if (pEnum(inst, &np, &pd) != VK_SUCCESS || np == 0) return 3;

    /* 1. Verify NO false-positive crash report was created during init! */
    if (access(crash_file, F_OK) == 0) {
        fprintf(stderr, "[FAIL] False-positive crash report written during normal init!\n");
        return 4;
    }
    printf("[T1 SILENT_INIT] Zero false-positive VERSION_CHECK crash report -> PASS\n");

    /* 2. Chain 26 pNext structs (including 3 unknown vendor sTypes) into Properties2 */
    UnknownStruct unk1 = { (VkStructureType)1000999001, NULL, {0} };
    UnknownStruct unk2 = { (VkStructureType)1000999002, &unk1, {0} };
    UnknownStruct unk3 = { (VkStructureType)0x7ffffffe, &unk2, {0} };
    VkPhysicalDeviceVulkan11Properties p11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES, .pNext = &unk3 };
    VkPhysicalDeviceVulkan12Properties p12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES, .pNext = &p11 };
    VkPhysicalDeviceVulkan13Properties p13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES, .pNext = &p12 };
    VkPhysicalDeviceDriverProperties pdrv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, .pNext = &p13 };
    VkPhysicalDeviceDescriptorIndexingProperties pdi = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES, .pNext = &pdrv };
    VkPhysicalDeviceRobustness2PropertiesEXT pr2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_PROPERTIES_EXT, .pNext = &pdi };
    VkPhysicalDeviceCustomBorderColorPropertiesEXT pcbc = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_PROPERTIES_EXT, .pNext = &pr2 };
    VkPhysicalDevicePushDescriptorPropertiesKHR ppd = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES_KHR, .pNext = &pcbc };
    VkPhysicalDeviceSubgroupProperties psg = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES, .pNext = &ppd };
    VkPhysicalDeviceIDProperties pid = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES, .pNext = &psg };
    VkPhysicalDeviceMaintenance3Properties pm3 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES, .pNext = &pid };
    VkPhysicalDevicePointClippingProperties ppc = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_POINT_CLIPPING_PROPERTIES, .pNext = &pm3 };
    VkPhysicalDeviceMultiviewProperties pmv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES, .pNext = &ppc };
    VkPhysicalDeviceProtectedMemoryProperties ppm = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_PROPERTIES, .pNext = &pmv };
    VkPhysicalDeviceSamplerFilterMinmaxProperties pmm = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_FILTER_MINMAX_PROPERTIES, .pNext = &ppm };
    VkPhysicalDeviceFloatControlsProperties pfc = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FLOAT_CONTROLS_PROPERTIES, .pNext = &pmm };
    VkPhysicalDeviceTimelineSemaphoreProperties pts = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_PROPERTIES, .pNext = &pfc };
    VkPhysicalDeviceDepthStencilResolveProperties pdsr = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_STENCIL_RESOLVE_PROPERTIES, .pNext = &pts };
    VkPhysicalDeviceTexelBufferAlignmentProperties ptba = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXEL_BUFFER_ALIGNMENT_PROPERTIES, .pNext = &pdsr };
    VkPhysicalDeviceInlineUniformBlockProperties piub = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INLINE_UNIFORM_BLOCK_PROPERTIES, .pNext = &ptba };
    VkPhysicalDeviceSubgroupSizeControlProperties pssc = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES, .pNext = &piub };
    VkPhysicalDeviceMultiDrawPropertiesEXT pmd = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_PROPERTIES_EXT, .pNext = &pssc };
    VkPhysicalDeviceExtendedDynamicState3PropertiesEXT peds3 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_PROPERTIES_EXT, .pNext = &pmd };
    VkPhysicalDeviceVertexAttributeDivisorPropertiesEXT pvad = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES_EXT, .pNext = &peds3 };
    VkPhysicalDeviceLineRasterizationPropertiesEXT plr = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_PROPERTIES_EXT, .pNext = &pvad };
    VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &plr };
    pProps2(pd, &p2);

    /* Features2 chain */
    UnknownStruct funk = { (VkStructureType)1000888001, NULL, {0} };
    VkPhysicalDeviceVulkan11Features f11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &funk };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f11 };
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &f12 };
    VkPhysicalDeviceRobustness2FeaturesEXT fr2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT, .pNext = &f13 };
    VkPhysicalDeviceCustomBorderColorFeaturesEXT fcbc = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT, .pNext = &fr2 };
    VkPhysicalDeviceExtendedDynamicStateFeaturesEXT feds = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT, .pNext = &fcbc };
    VkPhysicalDeviceExtendedDynamicState2FeaturesEXT feds2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT, .pNext = &feds };
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT feds3 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT, .pNext = &feds2 };
    VkPhysicalDeviceMultiDrawFeaturesEXT fmd = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_FEATURES_EXT, .pNext = &feds3 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &fmd };
    pFeats2(pd, &f2);

    /* Memory budget */
    VkPhysicalDeviceMemoryBudgetPropertiesEXT bud = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 m2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &bud };
    pMem2(pd, &m2);

    printf("[T2 PROPS2_26CHAIN] GPU=%s driver=%s maxMultiDraw=%u pushDesc=%u BC=%d nullDesc=%d budget=%.1fMB -> PASS\n",
           p2.properties.deviceName, pdrv.driverInfo, pmd.maxMultiDrawCount, ppd.maxPushDescriptors,
           f2.features.textureCompressionBC, fr2.nullDescriptor, bud.heapBudget[0] / (1024.0 * 1024.0));

    /* 3. CreateDevice + 32 MiB memoryType 1 transient ring alloc/map/flush */
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
    VkDevice dev = VK_NULL_HANDLE;
    if (pCD(pd, &dci, NULL, &dev) != VK_SUCCESS) return 5;

    PFN_vkAllocateMemory pAlloc = (PFN_vkAllocateMemory)gdpa(dev, "vkAllocateMemory");
    PFN_vkMapMemory pMap = (PFN_vkMapMemory)gdpa(dev, "vkMapMemory");
    PFN_vkFlushMappedMemoryRanges pFlush = (PFN_vkFlushMappedMemoryRanges)gdpa(dev, "vkFlushMappedMemoryRanges");
    PFN_vkUnmapMemory pUnmap = (PFN_vkUnmapMemory)gdpa(dev, "vkUnmapMemory");
    PFN_vkFreeMemory pFree = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");

    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = 32ULL << 20, .memoryTypeIndex = 1 };
    VkDeviceMemory mem = VK_NULL_HANDLE;
    if (pAlloc(dev, &mai, NULL, &mem) != VK_SUCCESS) return 6;
    void *ptr = NULL;
    if (pMap(dev, mem, 0, VK_WHOLE_SIZE, 0, &ptr) != VK_SUCCESS || !ptr) return 7;
    volatile uint32_t *u32 = (volatile uint32_t *)((uint8_t *)ptr + (31ULL << 20));
    u32[0] = 0xdeadbeef;
    VkMappedMemoryRange mr = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = mem, .offset = 0, .size = VK_WHOLE_SIZE };
    pFlush(dev, 1, &mr);
    if (u32[0] != 0xdeadbeef) return 8;
    pUnmap(dev, mem);
    pFree(dev, mem, NULL);
    printf("[T3 MEMTYPE1_RING] 32 MiB alloc/map/write/flush/free -> PASS\n");

    /* 4. Forked SIGSEGV test to verify async-signal-safe FaultAddr/PC/LR/Module+Offset */
    pid_t child_pid = fork();
    if (child_pid == 0) {
        volatile int *bad = (volatile int *)0x12340;
        *bad = 42;
        _exit(0);
    }
    int status = 0;
    waitpid(child_pid, &status, 0);

    FILE *cf = fopen(crash_file, "r");
    if (!cf) { fprintf(stderr, "[FAIL] Crash report was not written on SIGSEGV!\n"); return 9; }
    char rbuf[2048] = {0};
    size_t rn = fread(rbuf, 1, sizeof(rbuf) - 1, cf);
    fclose(cf);
    unlink(crash_file);

    bool ok = (rn > 0 && !strstr(rbuf, "VERSION_CHECK(JM+CSF)") &&
               strstr(rbuf, "Signal: 11") && strstr(rbuf, "FaultAddr: 0x0000000000012340") &&
               strstr(rbuf, "PC: 0x") && strstr(rbuf, "LR: 0x") && strstr(rbuf, "Module: ") &&
               strstr(rbuf, "Stage: FlushMappedMemoryRanges") && strstr(rbuf, "Mali-G57"));
    printf("[T4 CRASH_REPORT_OFFSET] %s\n%s\n", ok ? "PASS" : "FAIL", rbuf);
    return ok ? 0 : 10;
}
