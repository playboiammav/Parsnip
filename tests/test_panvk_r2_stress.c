/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>
#include <hardware/hwvulkan.h>
#include <android/hardware_buffer.h>

#include "tri_vs.h"
#include "tri_fs.h"
#include "quad_vs.h"
#include "quad_fs.h"
#include "bench_spv.h"

#define W 64
#define H 64
#define TW 4
#define TH 4

#define CHECK_VK(call) do { \
   VkResult _r = (call); \
   if (_r != VK_SUCCESS) { \
      fprintf(stderr, "FAIL: %s returned %d (line %d)\n", #call, (int)_r, __LINE__); \
      return 1; \
   } \
} while (0)

typedef int (*PFN_AHB_allocate)(const AHardwareBuffer_Desc *, AHardwareBuffer **);
typedef void (*PFN_AHB_release)(AHardwareBuffer *);
typedef int (*PFN_AHB_lock)(AHardwareBuffer *, uint64_t, int32_t, const void *, void **);
typedef int (*PFN_AHB_unlock)(AHardwareBuffer *, int32_t *);

static double now_ms(void) {
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static long read_vm_rss_kb(void) {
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

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp,
                              uint32_t type_bits, VkMemoryPropertyFlags req) {
   for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
      if ((type_bits & (1u << i)) && ((mp->memoryTypes[i].propertyFlags & req) == req))
         return i;
   }
   return UINT32_MAX;
}

struct ahb_target {
   AHardwareBuffer *ahb;
   VkImage image;
   VkDeviceMemory mem;
   VkImageView view;
};

int main(int argc, char **argv) {
   const char *icd_path = (argc > 1) ? argv[1] :
      "/data/local/tmp/mali_release/panvk_mali_kbase_v9/vulkan.panvk_kbase.so";

   void *nw = dlopen("/system/lib64/libnativewindow.so", RTLD_NOW | RTLD_GLOBAL);
   dlopen("/system/lib64/liblog.so", RTLD_NOW | RTLD_GLOBAL);
   dlopen("/system/lib64/libsync.so", RTLD_NOW | RTLD_GLOBAL);
   dlopen("/system/lib64/libhardware.so", RTLD_NOW | RTLD_GLOBAL);
   if (!nw) { fprintf(stderr, "dlopen libnativewindow: %s\n", dlerror()); return 1; }

   PFN_AHB_allocate p_alloc = (PFN_AHB_allocate)dlsym(nw, "AHardwareBuffer_allocate");
   PFN_AHB_release p_release = (PFN_AHB_release)dlsym(nw, "AHardwareBuffer_release");
   PFN_AHB_lock p_lock = (PFN_AHB_lock)dlsym(nw, "AHardwareBuffer_lock");
   PFN_AHB_unlock p_unlock = (PFN_AHB_unlock)dlsym(nw, "AHardwareBuffer_unlock");
   if (!p_alloc || !p_release || !p_lock || !p_unlock) {
      fprintf(stderr, "Missing AHardwareBuffer symbols\n");
      return 1;
   }

   void *lib = dlopen(icd_path, RTLD_NOW | RTLD_LOCAL);
   if (!lib) { fprintf(stderr, "dlopen panvk: %s\n", dlerror()); return 1; }

   hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
   if (!hmi || !hmi->common.methods || !hmi->common.methods->open) {
      fprintf(stderr, "Missing HMI symbol\n");
      return 1;
   }
   hw_device_t *hwdev = NULL;
   if (hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0, &hwdev) != 0 || !hwdev) {
      fprintf(stderr, "HMI open failed\n");
      return 1;
   }
   hwvulkan_device_t *vkdev = (hwvulkan_device_t *)hwdev;
   PFN_vkGetInstanceProcAddr gipa = vkdev->GetInstanceProcAddr;

   VkApplicationInfo app = {
      .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
      .pApplicationName = "panvk_r2_stress",
      .apiVersion = VK_API_VERSION_1_3,
   };
   VkInstanceCreateInfo ici = {
      .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
      .pApplicationInfo = &app,
   };
   VkInstance inst = VK_NULL_HANDLE;
   CHECK_VK(vkdev->CreateInstance(&ici, NULL, &inst));

#define IPROC(name) PFN_##name p_##name = (PFN_##name)gipa(inst, #name)
   IPROC(vkDestroyInstance);
   IPROC(vkEnumeratePhysicalDevices);
   IPROC(vkGetPhysicalDeviceProperties);
   IPROC(vkGetPhysicalDeviceFeatures);
   IPROC(vkGetPhysicalDeviceQueueFamilyProperties);
   IPROC(vkGetPhysicalDeviceMemoryProperties);
   IPROC(vkCreateDevice);
   IPROC(vkGetDeviceProcAddr);
#undef IPROC

   uint32_t ndev = 1;
   VkPhysicalDevice pdev = VK_NULL_HANDLE;
   CHECK_VK(p_vkEnumeratePhysicalDevices(inst, &ndev, &pdev));

   VkPhysicalDeviceProperties props;
   p_vkGetPhysicalDeviceProperties(pdev, &props);
   VkPhysicalDeviceFeatures feats;
   p_vkGetPhysicalDeviceFeatures(pdev, &feats);
   printf("Device: %s (API %u.%u.%u)\n", props.deviceName,
          VK_API_VERSION_MAJOR(props.apiVersion),
          VK_API_VERSION_MINOR(props.apiVersion),
          VK_API_VERSION_PATCH(props.apiVersion));
   printf("Features: multiDrawIndirect=%s drawIndirectFirstInstance=%s\n",
          feats.multiDrawIndirect ? "YES" : "NO",
          feats.drawIndirectFirstInstance ? "YES" : "NO");

   uint32_t qcount = 8;
   VkQueueFamilyProperties qprops[8];
   p_vkGetPhysicalDeviceQueueFamilyProperties(pdev, &qcount, qprops);
   uint32_t qfam = 0;
   for (uint32_t i = 0; i < qcount; i++) {
      if ((qprops[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
          (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) {
         qfam = i;
         break;
      }
   }

   float prio = 1.0f;
   VkDeviceQueueCreateInfo qci = {
      .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
      .queueFamilyIndex = qfam,
      .queueCount = 1,
      .pQueuePriorities = &prio,
   };
   const char *dev_exts[] = {
      VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME,
      VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
      VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME,
      VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME,
      VK_KHR_SAMPLER_YCBCR_CONVERSION_EXTENSION_NAME,
      VK_KHR_MAINTENANCE1_EXTENSION_NAME,
      VK_KHR_BIND_MEMORY_2_EXTENSION_NAME,
   };
   VkPhysicalDeviceDynamicRenderingFeatures dyn_feat = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES,
      .dynamicRendering = VK_TRUE,
   };
   VkPhysicalDeviceFeatures en_feats = {
      .multiDrawIndirect = feats.multiDrawIndirect,
      .drawIndirectFirstInstance = feats.drawIndirectFirstInstance,
   };
   VkDeviceCreateInfo dci = {
      .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
      .pNext = &dyn_feat,
      .queueCreateInfoCount = 1,
      .pQueueCreateInfos = &qci,
      .enabledExtensionCount = sizeof(dev_exts) / sizeof(dev_exts[0]),
      .ppEnabledExtensionNames = dev_exts,
      .pEnabledFeatures = &en_feats,
   };
   VkDevice dev = VK_NULL_HANDLE;
   CHECK_VK(p_vkCreateDevice(pdev, &dci, NULL, &dev));

#define DPROC(name) PFN_##name p_##name = (PFN_##name)p_vkGetDeviceProcAddr(dev, #name)
   DPROC(vkDestroyDevice);
   DPROC(vkGetDeviceQueue);
   DPROC(vkGetAndroidHardwareBufferPropertiesANDROID);
   DPROC(vkCreateImage);
   DPROC(vkDestroyImage);
   DPROC(vkGetImageMemoryRequirements);
   DPROC(vkBindImageMemory);
   DPROC(vkCreateImageView);
   DPROC(vkDestroyImageView);
   DPROC(vkCreateSampler);
   DPROC(vkDestroySampler);
   DPROC(vkCreateBuffer);
   DPROC(vkDestroyBuffer);
   DPROC(vkGetBufferMemoryRequirements);
   DPROC(vkBindBufferMemory);
   DPROC(vkAllocateMemory);
   DPROC(vkFreeMemory);
   DPROC(vkMapMemory);
   DPROC(vkUnmapMemory);
   DPROC(vkCreateDescriptorSetLayout);
   DPROC(vkDestroyDescriptorSetLayout);
   DPROC(vkCreateDescriptorPool);
   DPROC(vkDestroyDescriptorPool);
   DPROC(vkAllocateDescriptorSets);
   DPROC(vkUpdateDescriptorSets);
   DPROC(vkCreateShaderModule);
   DPROC(vkDestroyShaderModule);
   DPROC(vkCreatePipelineLayout);
   DPROC(vkDestroyPipelineLayout);
   DPROC(vkCreateGraphicsPipelines);
   DPROC(vkCreateComputePipelines);
   DPROC(vkDestroyPipeline);
   DPROC(vkCreateCommandPool);
   DPROC(vkDestroyCommandPool);
   DPROC(vkAllocateCommandBuffers);
   DPROC(vkResetCommandBuffer);
   DPROC(vkBeginCommandBuffer);
   DPROC(vkEndCommandBuffer);
   DPROC(vkCmdPipelineBarrier);
   DPROC(vkCmdCopyBufferToImage);
   DPROC(vkCmdBeginRendering);
   DPROC(vkCmdEndRendering);
   DPROC(vkCmdBindPipeline);
   DPROC(vkCmdBindDescriptorSets);
   DPROC(vkCmdBindIndexBuffer);
   DPROC(vkCmdDrawIndirect);
   DPROC(vkCmdDrawIndexedIndirect);
   DPROC(vkCmdDispatchIndirect);
   DPROC(vkCreateFence);
   DPROC(vkDestroyFence);
   DPROC(vkWaitForFences);
   DPROC(vkResetFences);
   DPROC(vkCreateSemaphore);
   DPROC(vkDestroySemaphore);
   DPROC(vkQueueSubmit);
   DPROC(vkQueueWaitIdle);
#undef DPROC

   VkQueue queue = VK_NULL_HANDLE;
   p_vkGetDeviceQueue(dev, qfam, 0, &queue);

   VkPhysicalDeviceMemoryProperties mp;
   p_vkGetPhysicalDeviceMemoryProperties(pdev, &mp);
   VkMemoryPropertyFlags host_flags =
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

   VkCommandPoolCreateInfo cpci = {
      .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
      .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
      .queueFamilyIndex = qfam,
   };
   VkCommandPool cpool = VK_NULL_HANDLE;
   CHECK_VK(p_vkCreateCommandPool(dev, &cpci, NULL, &cpool));

   /* Helper lambda-style macro to allocate an AHB + VkImage + VkImageView */
   #define CREATE_AHB_TARGET(t) do { \
      AHardwareBuffer_Desc _d = { \
         .width = W, .height = H, .layers = 1, \
         .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM, \
         .usage = AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT | \
                  AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | \
                  AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | \
                  AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, \
      }; \
      if (p_alloc(&_d, &(t).ahb) != 0 || !(t).ahb) { \
         fprintf(stderr, "AHardwareBuffer_allocate failed\n"); return 1; \
      } \
      VkAndroidHardwareBufferPropertiesANDROID _ap = { \
         .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID, \
      }; \
      CHECK_VK(p_vkGetAndroidHardwareBufferPropertiesANDROID(dev, (t).ahb, &_ap)); \
      VkExternalMemoryImageCreateInfo _emici = { \
         .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, \
         .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID, \
      }; \
      VkImageCreateInfo _ici = { \
         .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, \
         .pNext = &_emici, \
         .imageType = VK_IMAGE_TYPE_2D, \
         .format = VK_FORMAT_R8G8B8A8_UNORM, \
         .extent = { W, H, 1 }, \
         .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, \
         .tiling = VK_IMAGE_TILING_OPTIMAL, \
         .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, \
         .sharingMode = VK_SHARING_MODE_EXCLUSIVE, \
         .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, \
      }; \
      CHECK_VK(p_vkCreateImage(dev, &_ici, NULL, &(t).image)); \
      uint32_t _mt = find_mem_type(&mp, _ap.memoryTypeBits, 0); \
      VkImportAndroidHardwareBufferInfoANDROID _iahb = { \
         .sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID, \
         .buffer = (t).ahb, \
      }; \
      VkMemoryDedicatedAllocateInfo _mdai = { \
         .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, \
         .pNext = &_iahb, \
         .image = (t).image, \
      }; \
      VkMemoryAllocateInfo _mai = { \
         .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, \
         .pNext = &_mdai, \
         .allocationSize = _ap.allocationSize, \
         .memoryTypeIndex = _mt, \
      }; \
      CHECK_VK(p_vkAllocateMemory(dev, &_mai, NULL, &(t).mem)); \
      CHECK_VK(p_vkBindImageMemory(dev, (t).image, (t).mem, 0)); \
      VkImageViewCreateInfo _ivci = { \
         .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, \
         .image = (t).image, \
         .viewType = VK_IMAGE_VIEW_TYPE_2D, \
         .format = VK_FORMAT_R8G8B8A8_UNORM, \
         .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }, \
      }; \
      CHECK_VK(p_vkCreateImageView(dev, &_ivci, NULL, &(t).view)); \
   } while (0)

   #define DESTROY_AHB_TARGET(t) do { \
      p_vkDestroyImageView(dev, (t).view, NULL); \
      p_vkDestroyImage(dev, (t).image, NULL); \
      p_vkFreeMemory(dev, (t).mem, NULL); \
      p_release((t).ahb); \
   } while (0)

   #define CREATE_HOST_BUF(sz, usg, b, m, ptr) do { \
      VkBufferCreateInfo _bci = { \
         .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, \
         .size = (sz), .usage = (usg), .sharingMode = VK_SHARING_MODE_EXCLUSIVE, \
      }; \
      CHECK_VK(p_vkCreateBuffer(dev, &_bci, NULL, &(b))); \
      VkMemoryRequirements _mr; \
      p_vkGetBufferMemoryRequirements(dev, (b), &_mr); \
      VkMemoryAllocateInfo _mai = { \
         .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, \
         .allocationSize = _mr.size, \
         .memoryTypeIndex = find_mem_type(&mp, _mr.memoryTypeBits, host_flags), \
      }; \
      CHECK_VK(p_vkAllocateMemory(dev, &_mai, NULL, &(m))); \
      CHECK_VK(p_vkBindBufferMemory(dev, (b), (m), 0)); \
      CHECK_VK(p_vkMapMemory(dev, (m), 0, (sz), 0, (void **)&(ptr))); \
   } while (0)

   /* Create Triangle pipeline (used for Test 1 + Test 4) */
   VkShaderModule tri_vs_m, tri_fs_m;
   VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
   smci.codeSize = sizeof(g_tri_vs_spv); smci.pCode = g_tri_vs_spv;
   CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &tri_vs_m));
   smci.codeSize = sizeof(g_tri_fs_spv); smci.pCode = g_tri_fs_spv;
   CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &tri_fs_m));

   VkPipelineLayoutCreateInfo plci_empty = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
   VkPipelineLayout tri_layout = VK_NULL_HANDLE;
   CHECK_VK(p_vkCreatePipelineLayout(dev, &plci_empty, NULL, &tri_layout));

   VkFormat color_fmt = VK_FORMAT_R8G8B8A8_UNORM;
   VkPipelineRenderingCreateInfo prci = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
      .colorAttachmentCount = 1,
      .pColorAttachmentFormats = &color_fmt,
   };
   VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
   VkPipelineInputAssemblyStateCreateInfo ia = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
      .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
   };
   VkViewport vp = { 0, 0, (float)W, (float)H, 0.0f, 1.0f };
   VkRect2D sc = { {0, 0}, {W, H} };
   VkPipelineViewportStateCreateInfo vps = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1, .pViewports = &vp,
      .scissorCount = 1, .pScissors = &sc,
   };
   VkPipelineRasterizationStateCreateInfo rs = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL,
      .cullMode = VK_CULL_MODE_NONE,
      .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
      .lineWidth = 1.0f,
   };
   VkPipelineMultisampleStateCreateInfo ms = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
      .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
   };
   VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xF };
   VkPipelineColorBlendStateCreateInfo cb = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
      .attachmentCount = 1, .pAttachments = &cba,
   };
   VkPipelineShaderStageCreateInfo tri_stages[2] = {
      { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = tri_vs_m, .pName = "main" },
      { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = tri_fs_m, .pName = "main" },
   };
   VkGraphicsPipelineCreateInfo gpci = {
      .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
      .pNext = &prci,
      .stageCount = 2, .pStages = tri_stages,
      .pVertexInputState = &vi, .pInputAssemblyState = &ia,
      .pViewportState = &vps, .pRasterizationState = &rs,
      .pMultisampleState = &ms, .pColorBlendState = &cb,
      .layout = tri_layout,
   };
   VkPipeline tri_pipe = VK_NULL_HANDLE;
   CHECK_VK(p_vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &tri_pipe));

   /* =========================================================================
    * TEST 1: vkCmdDrawIndirect
    * ========================================================================= */
   struct ahb_target t1 = {0};
   CREATE_AHB_TARGET(t1);

   VkBuffer ind_draw_buf; VkDeviceMemory ind_draw_mem; VkDrawIndirectCommand *ind_draw_ptr;
   CREATE_HOST_BUF(sizeof(VkDrawIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                   ind_draw_buf, ind_draw_mem, ind_draw_ptr);
   ind_draw_ptr->vertexCount = 3;
   ind_draw_ptr->instanceCount = 1;
   ind_draw_ptr->firstVertex = 0;
   ind_draw_ptr->firstInstance = 0;

   VkCommandBuffer cmd = VK_NULL_HANDLE;
   VkCommandBufferAllocateInfo cbai = {
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
      .commandPool = cpool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1,
   };
   CHECK_VK(p_vkAllocateCommandBuffers(dev, &cbai, &cmd));
   VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
   CHECK_VK(p_vkBeginCommandBuffer(cmd, &cbbi));

   VkImageMemoryBarrier bar = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
      .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = t1.image,
      .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
      .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
   };
   p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                          0, 0, NULL, 0, NULL, 1, &bar);

   VkRenderingAttachmentInfo att = {
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = t1.view,
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue.color.float32 = { 0.0f, 1.0f, 1.0f, 1.0f },
   };
   VkRenderingInfo ri = {
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea = { {0, 0}, {W, H} },
      .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &att,
   };
   p_vkCmdBeginRendering(cmd, &ri);
   p_vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, tri_pipe);
   p_vkCmdDrawIndirect(cmd, ind_draw_buf, 0, 1, sizeof(VkDrawIndirectCommand));
   p_vkCmdEndRendering(cmd);
   CHECK_VK(p_vkEndCommandBuffer(cmd));

   VkSubmitInfo si = {
      .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
      .commandBufferCount = 1, .pCommandBuffers = &cmd,
   };
   CHECK_VK(p_vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
   CHECK_VK(p_vkQueueWaitIdle(queue));

   uint8_t *px = NULL;
   p_lock(t1.ahb, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, NULL, (void **)&px);
   int red = 0, cyan = 0, other = 0;
   for (int i = 0; i < W * H; i++) {
      uint8_t *p = px + i * 4;
      if (p[0] == 255 && p[1] == 0 && p[2] == 0 && p[3] == 255) red++;
      else if (p[0] == 0 && p[1] == 255 && p[2] == 255 && p[3] == 255) cyan++;
      else other++;
   }
   p_unlock(t1.ahb, NULL);
   int pass1 = (red == 512 && cyan == 3584 && other == 0);
   printf("[TEST 1] vkCmdDrawIndirect:        red=%d cyan=%d other=%d -> %s\n",
          red, cyan, other, pass1 ? "PASS" : "FAIL");
   DESTROY_AHB_TARGET(t1);
   p_vkDestroyBuffer(dev, ind_draw_buf, NULL);
   p_vkFreeMemory(dev, ind_draw_mem, NULL);
   if (!pass1) return 1;

   /* =========================================================================
    * TEST 2: vkCmdDrawIndexedIndirect (4x4 checkerboard textured quad)
    * ========================================================================= */
   struct ahb_target t2 = {0};
   CREATE_AHB_TARGET(t2);

   VkImageCreateInfo tici = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
      .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
      .extent = { TW, TH, 1 }, .mipLevels = 1, .arrayLayers = 1,
      .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
      .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
   };
   VkImage tex_img; CHECK_VK(p_vkCreateImage(dev, &tici, NULL, &tex_img));
   VkMemoryRequirements tmr; p_vkGetImageMemoryRequirements(dev, tex_img, &tmr);
   VkMemoryAllocateInfo tmai = {
      .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
      .allocationSize = tmr.size,
      .memoryTypeIndex = find_mem_type(&mp, tmr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT),
   };
   VkDeviceMemory tex_mem; CHECK_VK(p_vkAllocateMemory(dev, &tmai, NULL, &tex_mem));
   CHECK_VK(p_vkBindImageMemory(dev, tex_img, tex_mem, 0));
   VkImageViewCreateInfo tivci = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
      .image = tex_img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
      .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
   };
   VkImageView tex_view; CHECK_VK(p_vkCreateImageView(dev, &tivci, NULL, &tex_view));
   VkSamplerCreateInfo sci = {
      .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
   };
   VkSampler sampler; CHECK_VK(p_vkCreateSampler(dev, &sci, NULL, &sampler));

   VkBuffer tex_stage_buf; VkDeviceMemory tex_stage_mem; uint8_t *tex_ptr;
   CREATE_HOST_BUF(TW * TH * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, tex_stage_buf, tex_stage_mem, tex_ptr);
   for (int y = 0; y < TH; y++) {
      for (int x = 0; x < TW; x++) {
         uint8_t *c = tex_ptr + (y * TW + x) * 4;
         if ((x + y) & 1) { c[0] = 0; c[1] = 255; c[2] = 0; c[3] = 255; }   /* GREEN */
         else             { c[0] = 255; c[1] = 255; c[2] = 0; c[3] = 255; } /* YELLOW */
      }
   }

   VkBuffer idx_buf; VkDeviceMemory idx_mem; uint16_t *idx_ptr;
   CREATE_HOST_BUF(6 * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, idx_buf, idx_mem, idx_ptr);
   idx_ptr[0] = 0; idx_ptr[1] = 1; idx_ptr[2] = 2;
   idx_ptr[3] = 0; idx_ptr[4] = 2; idx_ptr[5] = 3;

   VkBuffer ind_idx_buf; VkDeviceMemory ind_idx_mem; VkDrawIndexedIndirectCommand *ind_idx_ptr;
   CREATE_HOST_BUF(sizeof(VkDrawIndexedIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                   ind_idx_buf, ind_idx_mem, ind_idx_ptr);
   ind_idx_ptr->indexCount = 6;
   ind_idx_ptr->instanceCount = 1;
   ind_idx_ptr->firstIndex = 0;
   ind_idx_ptr->vertexOffset = 0;
   ind_idx_ptr->firstInstance = 0;

   VkDescriptorSetLayoutBinding qdslb = {
      .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
   };
   VkDescriptorSetLayoutCreateInfo qdslci = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = 1, .pBindings = &qdslb,
   };
   VkDescriptorSetLayout qdsl; CHECK_VK(p_vkCreateDescriptorSetLayout(dev, &qdslci, NULL, &qdsl));
   VkDescriptorPoolSize qdps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 };
   VkDescriptorPoolCreateInfo qdpci = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &qdps,
   };
   VkDescriptorPool qdp; CHECK_VK(p_vkCreateDescriptorPool(dev, &qdpci, NULL, &qdp));
   VkDescriptorSetAllocateInfo qdsai = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
      .descriptorPool = qdp, .descriptorSetCount = 1, .pSetLayouts = &qdsl,
   };
   VkDescriptorSet qds; CHECK_VK(p_vkAllocateDescriptorSets(dev, &qdsai, &qds));
   VkDescriptorImageInfo qdii = {
      .sampler = sampler, .imageView = tex_view,
      .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
   };
   VkWriteDescriptorSet qwds = {
      .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
      .dstSet = qds, .dstBinding = 0, .descriptorCount = 1,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &qdii,
   };
   p_vkUpdateDescriptorSets(dev, 1, &qwds, 0, NULL);

   VkShaderModule qvs_m, qfs_m;
   smci.codeSize = sizeof(g_quad_vs_spv); smci.pCode = g_quad_vs_spv;
   CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &qvs_m));
   smci.codeSize = sizeof(g_quad_fs_spv); smci.pCode = g_quad_fs_spv;
   CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &qfs_m));
   VkPipelineLayoutCreateInfo qplci = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
      .setLayoutCount = 1, .pSetLayouts = &qdsl,
   };
   VkPipelineLayout qlayout; CHECK_VK(p_vkCreatePipelineLayout(dev, &qplci, NULL, &qlayout));
   VkPipelineShaderStageCreateInfo qstages[2] = {
      { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = qvs_m, .pName = "main" },
      { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = qfs_m, .pName = "main" },
   };
   gpci.pStages = qstages; gpci.layout = qlayout;
   VkPipeline quad_pipe; CHECK_VK(p_vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &quad_pipe));

   CHECK_VK(p_vkResetCommandBuffer(cmd, 0));
   CHECK_VK(p_vkBeginCommandBuffer(cmd, &cbbi));

   VkImageMemoryBarrier tbar1 = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = tex_img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
      .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
   };
   p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          0, 0, NULL, 0, NULL, 1, &tbar1);
   VkBufferImageCopy bic = {
      .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
      .imageExtent = { TW, TH, 1 },
   };
   p_vkCmdCopyBufferToImage(cmd, tex_stage_buf, tex_img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);

   VkImageMemoryBarrier tbar2[2] = {
      {
         .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
         .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
         .image = tex_img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
         .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
      },
      {
         .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
         .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
         .image = t2.image, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
         .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
      },
   };
   p_vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                          0, 0, NULL, 0, NULL, 2, tbar2);

   att.imageView = t2.view;
   p_vkCmdBeginRendering(cmd, &ri);
   p_vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, quad_pipe);
   p_vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, qlayout, 0, 1, &qds, 0, NULL);
   p_vkCmdBindIndexBuffer(cmd, idx_buf, 0, VK_INDEX_TYPE_UINT16);
   p_vkCmdDrawIndexedIndirect(cmd, ind_idx_buf, 0, 1, sizeof(VkDrawIndexedIndirectCommand));
   p_vkCmdEndRendering(cmd);
   CHECK_VK(p_vkEndCommandBuffer(cmd));

   CHECK_VK(p_vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
   CHECK_VK(p_vkQueueWaitIdle(queue));

   p_lock(t2.ahb, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, NULL, (void **)&px);
   int match = 0, mismatch = 0;
   for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
         int tx = (x * TW) / W;
         int ty = (y * TH) / H;
         uint8_t er = ((tx + ty) & 1) ? 0 : 255;
         uint8_t eg = 255, eb = 0, ea = 255;
         uint8_t *p = px + (y * W + x) * 4;
         if (p[0] == er && p[1] == eg && p[2] == eb && p[3] == ea) match++;
         else mismatch++;
      }
   }
   p_unlock(t2.ahb, NULL);
   int pass2 = (match == W * H && mismatch == 0);
   printf("[TEST 2] vkCmdDrawIndexedIndirect: match=%d/%d mismatch=%d -> %s\n",
          match, W * H, mismatch, pass2 ? "PASS" : "FAIL");

   DESTROY_AHB_TARGET(t2);
   p_vkDestroyPipeline(dev, quad_pipe, NULL);
   p_vkDestroyPipelineLayout(dev, qlayout, NULL);
   p_vkDestroyShaderModule(dev, qvs_m, NULL);
   p_vkDestroyShaderModule(dev, qfs_m, NULL);
   p_vkDestroyDescriptorPool(dev, qdp, NULL);
   p_vkDestroyDescriptorSetLayout(dev, qdsl, NULL);
   p_vkDestroySampler(dev, sampler, NULL);
   p_vkDestroyImageView(dev, tex_view, NULL);
   p_vkDestroyImage(dev, tex_img, NULL);
   p_vkFreeMemory(dev, tex_mem, NULL);
   p_vkDestroyBuffer(dev, tex_stage_buf, NULL); p_vkFreeMemory(dev, tex_stage_mem, NULL);
   p_vkDestroyBuffer(dev, idx_buf, NULL); p_vkFreeMemory(dev, idx_mem, NULL);
   p_vkDestroyBuffer(dev, ind_idx_buf, NULL); p_vkFreeMemory(dev, ind_idx_mem, NULL);
   if (!pass2) return 1;

   /* =========================================================================
    * TEST 3: vkCmdDispatchIndirect
    * ========================================================================= */
   VkBuffer cs_buf; VkDeviceMemory cs_mem; float *cs_ptr;
   CREATE_HOST_BUF(64 * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, cs_buf, cs_mem, cs_ptr);
   for (int i = 0; i < 64; i++) cs_ptr[i] = 1.0f;

   VkBuffer ind_disp_buf; VkDeviceMemory ind_disp_mem; VkDispatchIndirectCommand *ind_disp_ptr;
   CREATE_HOST_BUF(sizeof(VkDispatchIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                   ind_disp_buf, ind_disp_mem, ind_disp_ptr);
   ind_disp_ptr->x = 1; ind_disp_ptr->y = 1; ind_disp_ptr->z = 1;

   VkDescriptorSetLayoutBinding cdslb = {
      .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
   };
   VkDescriptorSetLayoutCreateInfo cdslci = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = 1, .pBindings = &cdslb,
   };
   VkDescriptorSetLayout cdsl; CHECK_VK(p_vkCreateDescriptorSetLayout(dev, &cdslci, NULL, &cdsl));
   VkDescriptorPoolSize cdps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 };
   VkDescriptorPoolCreateInfo cdpci = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &cdps,
   };
   VkDescriptorPool cdp; CHECK_VK(p_vkCreateDescriptorPool(dev, &cdpci, NULL, &cdp));
   VkDescriptorSetAllocateInfo cdsai = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
      .descriptorPool = cdp, .descriptorSetCount = 1, .pSetLayouts = &cdsl,
   };
   VkDescriptorSet cds; CHECK_VK(p_vkAllocateDescriptorSets(dev, &cdsai, &cds));
   VkDescriptorBufferInfo cdbi = { .buffer = cs_buf, .offset = 0, .range = 64 * sizeof(float) };
   VkWriteDescriptorSet cwds = {
      .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
      .dstSet = cds, .dstBinding = 0, .descriptorCount = 1,
      .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &cdbi,
   };
   p_vkUpdateDescriptorSets(dev, 1, &cwds, 0, NULL);

   VkShaderModule cs_m;
   smci.codeSize = sizeof(g_bench_spv); smci.pCode = g_bench_spv;
   CHECK_VK(p_vkCreateShaderModule(dev, &smci, NULL, &cs_m));
   VkPipelineLayoutCreateInfo cplci = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
      .setLayoutCount = 1, .pSetLayouts = &cdsl,
   };
   VkPipelineLayout clayout; CHECK_VK(p_vkCreatePipelineLayout(dev, &cplci, NULL, &clayout));
   VkComputePipelineCreateInfo cpci_pipe = {
      .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
      .stage = {
         .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = cs_m, .pName = "main",
      },
      .layout = clayout,
   };
   VkPipeline cs_pipe; CHECK_VK(p_vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci_pipe, NULL, &cs_pipe));

   CHECK_VK(p_vkResetCommandBuffer(cmd, 0));
   CHECK_VK(p_vkBeginCommandBuffer(cmd, &cbbi));
   p_vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cs_pipe);
   p_vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, clayout, 0, 1, &cds, 0, NULL);
   p_vkCmdDispatchIndirect(cmd, ind_disp_buf, 0);
   CHECK_VK(p_vkEndCommandBuffer(cmd));

   CHECK_VK(p_vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
   CHECK_VK(p_vkQueueWaitIdle(queue));

   int pass3 = (fabsf(cs_ptr[0] - 1.002563f) < 1e-4f && fabsf(cs_ptr[63] - 1.002563f) < 1e-4f);
   printf("[TEST 3] vkCmdDispatchIndirect:    data[0]=%.6f data[63]=%.6f (expected ~1.002563) -> %s\n",
          cs_ptr[0], cs_ptr[63], pass3 ? "PASS" : "FAIL");
   if (!pass3) return 1;

   /* =========================================================================
    * TEST 4: 100-frame pipelined AHardwareBuffer stress loop (Fence + Semaphore)
    * ========================================================================= */
   struct ahb_target ring[3] = {0};
   for (int i = 0; i < 3; i++) CREATE_AHB_TARGET(ring[i]);

   VkBuffer stress_ind_buf; VkDeviceMemory stress_ind_mem; VkDrawIndirectCommand *stress_ind_ptr;
   CREATE_HOST_BUF(sizeof(VkDrawIndirectCommand), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                   stress_ind_buf, stress_ind_mem, stress_ind_ptr);
   stress_ind_ptr->vertexCount = 3;
   stress_ind_ptr->instanceCount = 1;
   stress_ind_ptr->firstVertex = 0;
   stress_ind_ptr->firstInstance = 0;

   VkCommandBuffer cs_cmds[2], gfx_cmds[2];
   VkFence fences[2];
   VkSemaphore sems[2];
   VkCommandBufferAllocateInfo cbai2 = {
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
      .commandPool = cpool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 2,
   };
   CHECK_VK(p_vkAllocateCommandBuffers(dev, &cbai2, cs_cmds));
   CHECK_VK(p_vkAllocateCommandBuffers(dev, &cbai2, gfx_cmds));
   VkFenceCreateInfo fci = {
      .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
      .flags = VK_FENCE_CREATE_SIGNALED_BIT,
   };
   VkSemaphoreCreateInfo semci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
   for (int i = 0; i < 2; i++) {
      CHECK_VK(p_vkCreateFence(dev, &fci, NULL, &fences[i]));
      CHECK_VK(p_vkCreateSemaphore(dev, &semci, NULL, &sems[i]));
   }

   /* Warmup 5 frames before measuring VmRSS baseline */
   for (int f = 0; f < 5; f++) {
      int s = f & 1;
      CHECK_VK(p_vkWaitForFences(dev, 1, &fences[s], VK_TRUE, UINT64_MAX));
      CHECK_VK(p_vkResetFences(dev, 1, &fences[s]));
      CHECK_VK(p_vkResetCommandBuffer(gfx_cmds[s], 0));
      CHECK_VK(p_vkBeginCommandBuffer(gfx_cmds[s], &cbbi));
      bar.image = ring[f % 3].image;
      p_vkCmdPipelineBarrier(gfx_cmds[s], VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             0, 0, NULL, 0, NULL, 1, &bar);
      att.imageView = ring[f % 3].view;
      p_vkCmdBeginRendering(gfx_cmds[s], &ri);
      p_vkCmdBindPipeline(gfx_cmds[s], VK_PIPELINE_BIND_POINT_GRAPHICS, tri_pipe);
      p_vkCmdDrawIndirect(gfx_cmds[s], stress_ind_buf, 0, 1, sizeof(VkDrawIndirectCommand));
      p_vkCmdEndRendering(gfx_cmds[s]);
      CHECK_VK(p_vkEndCommandBuffer(gfx_cmds[s]));
      VkSubmitInfo gsi = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &gfx_cmds[s] };
      CHECK_VK(p_vkQueueSubmit(queue, 1, &gsi, fences[s]));
   }
   CHECK_VK(p_vkQueueWaitIdle(queue));

   long rss_before = read_vm_rss_kb();
   double t0 = now_ms();
   const int NFRAMES = 100;
   for (int f = 0; f < NFRAMES; f++) {
      int s = f & 1;
      int tgt = f % 3;
      CHECK_VK(p_vkWaitForFences(dev, 1, &fences[s], VK_TRUE, UINT64_MAX));
      CHECK_VK(p_vkResetFences(dev, 1, &fences[s]));

      /* Pass A: Compute indirect -> signals sems[s] */
      CHECK_VK(p_vkResetCommandBuffer(cs_cmds[s], 0));
      CHECK_VK(p_vkBeginCommandBuffer(cs_cmds[s], &cbbi));
      p_vkCmdBindPipeline(cs_cmds[s], VK_PIPELINE_BIND_POINT_COMPUTE, cs_pipe);
      p_vkCmdBindDescriptorSets(cs_cmds[s], VK_PIPELINE_BIND_POINT_COMPUTE, clayout, 0, 1, &cds, 0, NULL);
      p_vkCmdDispatchIndirect(cs_cmds[s], ind_disp_buf, 0);
      CHECK_VK(p_vkEndCommandBuffer(cs_cmds[s]));

      VkSubmitInfo csi = {
         .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
         .commandBufferCount = 1, .pCommandBuffers = &cs_cmds[s],
         .signalSemaphoreCount = 1, .pSignalSemaphores = &sems[s],
      };
      CHECK_VK(p_vkQueueSubmit(queue, 1, &csi, VK_NULL_HANDLE));

      /* Pass B: Graphics indirect -> waits on sems[s], signals fences[s] */
      CHECK_VK(p_vkResetCommandBuffer(gfx_cmds[s], 0));
      CHECK_VK(p_vkBeginCommandBuffer(gfx_cmds[s], &cbbi));
      bar.image = ring[tgt].image;
      p_vkCmdPipelineBarrier(gfx_cmds[s], VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             0, 0, NULL, 0, NULL, 1, &bar);
      att.imageView = ring[tgt].view;
      p_vkCmdBeginRendering(gfx_cmds[s], &ri);
      p_vkCmdBindPipeline(gfx_cmds[s], VK_PIPELINE_BIND_POINT_GRAPHICS, tri_pipe);
      p_vkCmdDrawIndirect(gfx_cmds[s], stress_ind_buf, 0, 1, sizeof(VkDrawIndirectCommand));
      p_vkCmdEndRendering(gfx_cmds[s]);
      CHECK_VK(p_vkEndCommandBuffer(gfx_cmds[s]));

      VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
      VkSubmitInfo gsi = {
         .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
         .waitSemaphoreCount = 1, .pWaitSemaphores = &sems[s], .pWaitDstStageMask = &wait_stage,
         .commandBufferCount = 1, .pCommandBuffers = &gfx_cmds[s],
      };
      CHECK_VK(p_vkQueueSubmit(queue, 1, &gsi, fences[s]));
   }
   CHECK_VK(p_vkQueueWaitIdle(queue));
   double elapsed = now_ms() - t0;
   long rss_after = read_vm_rss_kb();

   /* Spot-check final frame AHB pixels */
   p_lock(ring[(NFRAMES - 1) % 3].ahb, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, NULL, (void **)&px);
   red = 0; cyan = 0; other = 0;
   for (int i = 0; i < W * H; i++) {
      uint8_t *p = px + i * 4;
      if (p[0] == 255 && p[1] == 0 && p[2] == 0 && p[3] == 255) red++;
      else if (p[0] == 0 && p[1] == 255 && p[2] == 255 && p[3] == 255) cyan++;
      else other++;
   }
   p_unlock(ring[(NFRAMES - 1) % 3].ahb, NULL);
   int pass4 = (red == 512 && cyan == 3584 && other == 0);

   printf("[TEST 4] 100-frame AHB stress:     total=%.2f ms avg=%.3f ms/frame (%.1f FPS) "
          "VmRSS: %ld -> %ld KiB (delta=%+ld KiB) final_px(r=%d c=%d o=%d) -> %s\n",
          elapsed, elapsed / NFRAMES, (NFRAMES * 1000.0) / elapsed,
          rss_before, rss_after, rss_after - rss_before,
          red, cyan, other, pass4 ? "PASS" : "FAIL");

   for (int i = 0; i < 2; i++) {
      p_vkDestroyFence(dev, fences[i], NULL);
      p_vkDestroySemaphore(dev, sems[i], NULL);
   }
   for (int i = 0; i < 3; i++) DESTROY_AHB_TARGET(ring[i]);
   p_vkDestroyBuffer(dev, stress_ind_buf, NULL); p_vkFreeMemory(dev, stress_ind_mem, NULL);
   p_vkDestroyPipeline(dev, cs_pipe, NULL);
   p_vkDestroyPipelineLayout(dev, clayout, NULL);
   p_vkDestroyShaderModule(dev, cs_m, NULL);
   p_vkDestroyDescriptorPool(dev, cdp, NULL);
   p_vkDestroyDescriptorSetLayout(dev, cdsl, NULL);
   p_vkDestroyBuffer(dev, cs_buf, NULL); p_vkFreeMemory(dev, cs_mem, NULL);
   p_vkDestroyBuffer(dev, ind_disp_buf, NULL); p_vkFreeMemory(dev, ind_disp_mem, NULL);
   p_vkDestroyPipeline(dev, tri_pipe, NULL);
   p_vkDestroyPipelineLayout(dev, tri_layout, NULL);
   p_vkDestroyShaderModule(dev, tri_vs_m, NULL);
   p_vkDestroyShaderModule(dev, tri_fs_m, NULL);
   p_vkDestroyCommandPool(dev, cpool, NULL);
   p_vkDestroyDevice(dev, NULL);
   p_vkDestroyInstance(inst, NULL);
   hwdev->close(hwdev);
   dlclose(lib);
   dlclose(nw);

   printf("OVERALL R2 VERIFICATION: %s\n", (pass1 && pass2 && pass3 && pass4) ? "ALL PASS" : "FAIL");
   return (pass1 && pass2 && pass3 && pass4) ? 0 : 1;
}
