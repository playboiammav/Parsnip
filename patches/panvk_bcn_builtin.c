/*
 * Built-in GPU BC1-BC7 Decompression & VK_EXT_multi_draw Engine for PanVK-on-kbase.
 * Hooks directly into Mesa's Android HAL HMI (vk_android_hal_open) when
 * PANVK_BCN is unset or != "0".
 */
#define _GNU_SOURCE
#include <android/log.h>
#include <ctype.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <ucontext.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <hardware/hwvulkan.h>

#include "bcn_shaders/bc1_decode_spv.h"
#include "bcn_shaders/bc2_decode_spv.h"
#include "bcn_shaders/bc3_decode_spv.h"
#include "bcn_shaders/bc4_decode_spv.h"
#include "bcn_shaders/bc5_decode_spv.h"
#include "bcn_shaders/bc6h_decode_spv.h"
#include "bcn_shaders/bc7_decode_spv.h"
#include "bcn_shaders/bc1_lowmem_spv.h"
#include "bcn_shaders/bc3_lowmem_spv.h"
#include "bcn_shaders/bcn_blit_spv.h"
#include "bcn_shaders/bcn_depth_blit_spv.h"

#define MAX_INSTANCES 64
#define MAX_DEVICES 64
#define MAX_BCN_IMAGES 2048
#define MAX_CACHED_VIEWS 64
#define HIDDEN __attribute__((visibility("hidden")))

typedef enum {
    BCN_FAMILY_NONE = -1,
    BCN_FAMILY_BC1 = 0,
    BCN_FAMILY_BC2 = 1,
    BCN_FAMILY_BC3 = 2,
    BCN_FAMILY_BC4 = 3,
    BCN_FAMILY_BC5 = 4,
    BCN_FAMILY_BC6H = 5,
    BCN_FAMILY_BC7 = 6,
    BCN_FAMILY_BC1_LOWMEM = 7,
    BCN_FAMILY_BC3_LOWMEM = 8,
    BCN_FAMILY_COUNT = 9
} BCnFamily;

typedef struct {
    BCnFamily family;
    VkFormat backing_format;
    VkFormat storage_format;
    uint32_t block_bytes;
    uint32_t mode_flags;
    bool needs_mutable;
} BCnFormatInfo;

static bool bcn_is_lowmem_mode(void) {
    const char *m = getenv("PANVK_BC_MODE");
    return (m && strcasecmp(m, "lowmem") == 0);
}

static bool get_bcn_format_info(VkFormat fmt, BCnFormatInfo* out) {
    memset(out, 0, sizeof(*out));
    out->family = BCN_FAMILY_NONE;
    bool lowmem = bcn_is_lowmem_mode();
    switch (fmt) {
    case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
        if (lowmem) {
            out->family = BCN_FAMILY_BC1_LOWMEM; out->backing_format = VK_FORMAT_R5G6B5_UNORM_PACK16;
            out->storage_format = VK_FORMAT_R16_UINT; out->block_bytes = 8; out->mode_flags = 0; out->needs_mutable = true; return true;
        }
        out->family = BCN_FAMILY_BC1; out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 8; out->mode_flags = 0; return true;
    case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC1; out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 8; out->mode_flags = 0; out->needs_mutable = true; return true;
    case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
        if (lowmem) {
            out->family = BCN_FAMILY_BC1_LOWMEM; out->backing_format = VK_FORMAT_R5G6B5_UNORM_PACK16;
            out->storage_format = VK_FORMAT_R16_UINT; out->block_bytes = 8; out->mode_flags = 1; out->needs_mutable = true; return true;
        }
        out->family = BCN_FAMILY_BC1; out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 8; out->mode_flags = 1; return true;
    case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC1; out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 8; out->mode_flags = 1; out->needs_mutable = true; return true;
    case VK_FORMAT_BC2_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC2; out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 16; return true;
    case VK_FORMAT_BC2_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC2; out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 16; out->needs_mutable = true; return true;
    case VK_FORMAT_BC3_UNORM_BLOCK:
        if (lowmem) {
            out->family = BCN_FAMILY_BC3_LOWMEM; out->backing_format = VK_FORMAT_R4G4B4A4_UNORM_PACK16;
            out->storage_format = VK_FORMAT_R16_UINT; out->block_bytes = 16; out->needs_mutable = true; return true;
        }
        out->family = BCN_FAMILY_BC3; out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 16; return true;
    case VK_FORMAT_BC3_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC3; out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 16; out->needs_mutable = true; return true;
    case VK_FORMAT_BC4_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC4; out->backing_format = VK_FORMAT_R8_UNORM;
        out->storage_format = VK_FORMAT_R8_UINT; out->block_bytes = 8; out->mode_flags = 0; out->needs_mutable = true; return true;
    case VK_FORMAT_BC4_SNORM_BLOCK:
        out->family = BCN_FAMILY_BC4; out->backing_format = VK_FORMAT_R8_SNORM;
        out->storage_format = VK_FORMAT_R8_UINT; out->block_bytes = 8; out->mode_flags = 1; out->needs_mutable = true; return true;
    case VK_FORMAT_BC5_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC5; out->backing_format = VK_FORMAT_R8G8_UNORM;
        out->storage_format = VK_FORMAT_R8G8_UINT; out->block_bytes = 16; out->mode_flags = 0; out->needs_mutable = true; return true;
    case VK_FORMAT_BC5_SNORM_BLOCK:
        out->family = BCN_FAMILY_BC5; out->backing_format = VK_FORMAT_R8G8_SNORM;
        out->storage_format = VK_FORMAT_R8G8_UINT; out->block_bytes = 16; out->mode_flags = 1; out->needs_mutable = true; return true;
    case VK_FORMAT_BC6H_UFLOAT_BLOCK: {
        const char *fc = getenv("PARSNIP_FP16_CLAMP");
        uint32_t clamp_bit = (fc && fc[0] == '1') ? 2u : 0u;
        out->family = BCN_FAMILY_BC6H; out->backing_format = VK_FORMAT_R16G16B16A16_SFLOAT;
        out->storage_format = VK_FORMAT_R16G16B16A16_SFLOAT; out->block_bytes = 16; out->mode_flags = 0u | clamp_bit; return true;
    }
    case VK_FORMAT_BC6H_SFLOAT_BLOCK: {
        const char *fc = getenv("PARSNIP_FP16_CLAMP");
        uint32_t clamp_bit = (fc && fc[0] == '1') ? 2u : 0u;
        out->family = BCN_FAMILY_BC6H; out->backing_format = VK_FORMAT_R16G16B16A16_SFLOAT;
        out->storage_format = VK_FORMAT_R16G16B16A16_SFLOAT; out->block_bytes = 16; out->mode_flags = 1u | clamp_bit; return true;
    }
    case VK_FORMAT_BC7_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC7; out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 16; return true;
    case VK_FORMAT_BC7_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC7; out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM; out->block_bytes = 16; out->needs_mutable = true; return true;
    default:
        return false;
    }
}

static void get_family_spv(BCnFamily fam, const uint32_t** code, size_t* size) {
    switch (fam) {
    case BCN_FAMILY_BC1:  *code = g_bc1_decode_spv;  *size = sizeof(g_bc1_decode_spv);  break;
    case BCN_FAMILY_BC2:  *code = g_bc2_decode_spv;  *size = sizeof(g_bc2_decode_spv);  break;
    case BCN_FAMILY_BC3:  *code = g_bc3_decode_spv;  *size = sizeof(g_bc3_decode_spv);  break;
    case BCN_FAMILY_BC4:  *code = g_bc4_decode_spv;  *size = sizeof(g_bc4_decode_spv);  break;
    case BCN_FAMILY_BC5:  *code = g_bc5_decode_spv;  *size = sizeof(g_bc5_decode_spv);  break;
    case BCN_FAMILY_BC6H: *code = g_bc6h_decode_spv; *size = sizeof(g_bc6h_decode_spv); break;
    case BCN_FAMILY_BC7:  *code = g_bc7_decode_spv;  *size = sizeof(g_bc7_decode_spv);  break;
    case BCN_FAMILY_BC1_LOWMEM: *code = g_bc1_lowmem_spv; *size = sizeof(g_bc1_lowmem_spv); break;
    case BCN_FAMILY_BC3_LOWMEM: *code = g_bc3_lowmem_spv; *size = sizeof(g_bc3_lowmem_spv); break;
    default: *code = NULL; *size = 0; break;
    }
}

typedef struct {
    uint32_t src_word_offset;
    uint32_t img_width;
    uint32_t img_height;
    uint32_t row_stride_blocks;
    uint32_t dst_offset_x;
    uint32_t dst_offset_y;
    uint32_t mode_flags;
} BCnPushConstants;

typedef struct {
    uint32_t src_w, src_h;
    int32_t  src_x0, src_y0, src_dx, src_dy;
    uint32_t dst_w, dst_h;
    uint32_t is_d16, dst_word_off;
} DepthBlitPushConstants;

typedef struct {
    bool in_use;
    void* dev_key;
    VkImage image;
    VkFormat format;
    uint32_t width, height;
} TrackedDepthImage;

#define MAX_DEPTH_IMAGES 512
static TrackedDepthImage g_depth_images[MAX_DEPTH_IMAGES];

typedef struct {
    bool in_use;
    void* dev_key;
    VkImage image;
    VkFormat view_format;
} TrackedColorImage;

#define MAX_COLOR_IMAGES 2048
static TrackedColorImage g_color_images[MAX_COLOR_IMAGES];

#define MAX_BLIT_DSETS 128
#define MAX_BLIT_VIEWS 256

typedef struct {
    bool in_use;
    VkImage image;
    uint32_t mip;
    uint32_t layer;
    VkFormat fmt;
    VkImageView view;
} BlitCachedView;

typedef struct {
    int32_t src_x0, src_y0, src_dx, src_dy;
    int32_t dst_x0, dst_y0, dst_w, dst_h;
    uint32_t filter_linear;
} BCnBlitPushConstants;

typedef struct {
    void* key;
    PFN_vkGetInstanceProcAddr next_gipa;
    PFN_vkGetDeviceProcAddr next_gdpa_inst;
    PFN_vkDestroyInstance destroy_instance;
    PFN_vkEnumerateDeviceExtensionProperties enum_dev_exts;
    PFN_vkCreateDevice create_device;
    PFN_vkGetPhysicalDeviceFeatures get_phys_features;
    PFN_vkGetPhysicalDeviceFeatures2 get_phys_features2;
    PFN_vkGetPhysicalDeviceFeatures2KHR get_phys_features2_khr;
    PFN_vkGetPhysicalDeviceProperties get_phys_props;
    PFN_vkGetPhysicalDeviceProperties2 get_phys_props2;
    PFN_vkGetPhysicalDeviceProperties2KHR get_phys_props2_khr;
    PFN_vkGetPhysicalDeviceFormatProperties get_phys_fmt_props;
    PFN_vkGetPhysicalDeviceFormatProperties2 get_phys_fmt_props2;
    PFN_vkGetPhysicalDeviceFormatProperties2KHR get_phys_fmt_props2_khr;
} InstanceData;

typedef struct {
    void* key;
    VkDevice device;
    PFN_vkGetDeviceProcAddr next_gdpa;
    PFN_vkDestroyDevice destroy_device;
    PFN_vkCmdDraw cmd_draw;
    PFN_vkCmdDrawIndexed cmd_draw_indexed;
    PFN_vkCreateBuffer create_buffer;
    PFN_vkCreateImage create_image;
    PFN_vkDestroyImage destroy_image;
    PFN_vkCreateImageView create_image_view;
    PFN_vkDestroyImageView destroy_image_view;
    PFN_vkCreateShaderModule create_shader_module;
    PFN_vkDestroyShaderModule destroy_shader_module;
    PFN_vkCreateDescriptorSetLayout create_dsl;
    PFN_vkDestroyDescriptorSetLayout destroy_dsl;
    PFN_vkCreatePipelineLayout create_pl;
    PFN_vkDestroyPipelineLayout destroy_pl;
    PFN_vkCreateComputePipelines create_compute_pipelines;
    PFN_vkDestroyPipeline destroy_pipeline;
    PFN_vkCreateDescriptorPool create_dpool;
    PFN_vkDestroyDescriptorPool destroy_dpool;
    PFN_vkAllocateDescriptorSets alloc_dsets;
    PFN_vkUpdateDescriptorSets update_dsets;
    PFN_vkCmdBindPipeline cmd_bind_pipeline;
    PFN_vkCmdBindDescriptorSets cmd_bind_dsets;
    PFN_vkCmdPushConstants cmd_push_constants;
    PFN_vkCmdDispatch cmd_dispatch;
    PFN_vkCmdPipelineBarrier cmd_pipeline_barrier;
    PFN_vkCmdCopyBufferToImage cmd_copy_buf_to_img;
    PFN_vkCmdCopyBufferToImage2 cmd_copy_buf_to_img2;
    PFN_vkCmdCopyBufferToImage2KHR cmd_copy_buf_to_img2_khr;
    PFN_vkCmdCopyImage cmd_copy_image;
    PFN_vkCmdCopyImage2 cmd_copy_image2;
    PFN_vkCmdCopyImage2KHR cmd_copy_image2_khr;
    PFN_vkCmdBlitImage cmd_blit_image;
    PFN_vkCmdBlitImage2 cmd_blit_image2;
    PFN_vkCmdBlitImage2KHR cmd_blit_image2_khr;
    PFN_vkCmdCopyImageToBuffer cmd_copy_img_to_buf;
    PFN_vkCmdCopyImageToBuffer2 cmd_copy_img_to_buf2;
    PFN_vkCmdCopyImageToBuffer2KHR cmd_copy_img_to_buf2_khr;
    PFN_vkDeviceWaitIdle device_wait_idle;
    PFN_vkCreateSwapchainKHR create_swapchain;
    PFN_vkAllocateCommandBuffers alloc_cmd_bufs;
    PFN_vkFreeCommandBuffers free_cmd_bufs;
    PFN_vkCreatePipelineCache create_pipeline_cache;
    PFN_vkDestroyPipelineCache destroy_pipeline_cache;
    PFN_vkGetPipelineCacheData get_pipeline_cache_data;
    PFN_vkDestroyBuffer destroy_buffer;
    PFN_vkGetBufferMemoryRequirements get_buf_mem_reqs;
    PFN_vkAllocateMemory alloc_mem;
    PFN_vkFreeMemory free_mem;
    PFN_vkMapMemory map_mem;
    PFN_vkFlushMappedMemoryRanges flush_mem;
    PFN_vkCreateGraphicsPipelines create_gfx_pipelines;
    PFN_vkUpdateDescriptorSets update_dsets_orig;
    PFN_vkQueueSubmit queue_submit;
    PFN_vkQueuePresentKHR queue_present;
    PFN_vkBindBufferMemory bind_buf_mem;

    bool bcn_shared_init;
    bool bcn_shared_ok;
    VkDescriptorSetLayout bcn_dsl;
    VkPipelineLayout bcn_pl;
    VkDescriptorPool bcn_dpool;
    VkPipelineCache bcn_pcache;
    uint8_t pipeline_cache_uuid[VK_UUID_SIZE];
    bool fam_init_done[BCN_FAMILY_COUNT];
    VkShaderModule fam_sm[BCN_FAMILY_COUNT];
    VkPipeline fam_pipe[BCN_FAMILY_COUNT];

    bool blit_init_done;
    VkDescriptorSetLayout blit_dsl;
    VkPipelineLayout blit_pl;
    VkShaderModule blit_sm;
    VkPipeline blit_pipe;
    VkDescriptorPool blit_dpool;
    VkDescriptorSet blit_dsets[MAX_BLIT_DSETS];
    uint32_t blit_dset_idx;
    BlitCachedView blit_views[MAX_BLIT_VIEWS];
    uint32_t blit_view_next;

    bool depth_blit_init_done;
    VkDescriptorSetLayout depth_dsl;
    VkPipelineLayout depth_pl;
    VkShaderModule depth_sm;
    VkPipeline depth_pipe;
    VkBuffer depth_buf;
    VkDeviceMemory depth_mem;
    VkDeviceSize depth_buf_size;

    uint32_t native_bc_mask; /* bit 0=BC1, 1=BC2, 2=BC3 natively supported by HW */
} DeviceData;

typedef struct {
    uint32_t mip;
    uint32_t layer;
    VkImageView view;
} CachedView;

typedef struct {
    bool in_use;
    void* dev_key;
    VkDevice device;
    VkImage image;
    VkFormat orig_format;
    BCnFormatInfo fmt_info;
    uint32_t view_count;
    CachedView views[MAX_CACHED_VIEWS];
} TrackedBCnImage;

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static PFN_vkGetInstanceProcAddr g_real_gipa = NULL;
static PFN_vkCreateInstance g_real_create_instance = NULL;
static InstanceData g_instances[MAX_INSTANCES];
static DeviceData g_devices[MAX_DEVICES];
static TrackedBCnImage g_bcn_images[MAX_BCN_IMAGES];

#define MAX_TRACKED_CMDS 4096
typedef struct {
    VkCommandBuffer cmd;
    void* dev_key;
} TrackedCmdBuf;

static TrackedCmdBuf g_cmd_map[MAX_TRACKED_CMDS];
static volatile const char *g_crash_stage = "init";
static char g_crash_gpu_info[128] = "uninitialized";

static void parsnip_update_gpu_info(const VkPhysicalDeviceProperties *p) {
    if (!p || !p->deviceName[0]) return;
    snprintf(g_crash_gpu_info, sizeof(g_crash_gpu_info), "%s (0x%04x:0x%04x API %u.%u.%u)",
             p->deviceName, p->vendorID, p->deviceID,
             VK_API_VERSION_MAJOR(p->apiVersion),
             VK_API_VERSION_MINOR(p->apiVersion),
             VK_API_VERSION_PATCH(p->apiVersion));
}

static bool get_inst(const void* h, InstanceData* out) {
    if (!h) return false;
    bool found = false;
    int first_active = -1;
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_INSTANCES; ++i) {
        if (!g_instances[i].key) continue;
        if (first_active < 0) first_active = i;
        if (g_instances[i].key == h) { *out = g_instances[i]; found = true; break; }
    }
    if (!found && first_active >= 0) {
        *out = g_instances[first_active];
        found = true;
    }
    pthread_mutex_unlock(&g_mutex);
    return found;
}

static void store_inst(const InstanceData* d) {
    pthread_mutex_lock(&g_mutex);
    int free_slot = -1;
    for (int i = 0; i < MAX_INSTANCES; ++i) {
        if (g_instances[i].key == d->key) { g_instances[i] = *d; pthread_mutex_unlock(&g_mutex); return; }
        if (free_slot < 0 && !g_instances[i].key) free_slot = i;
    }
    if (free_slot >= 0) g_instances[free_slot] = *d;
    pthread_mutex_unlock(&g_mutex);
}

static void remove_inst(const void* h) {
    if (!h) return;
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_INSTANCES; ++i) {
        if (g_instances[i].key == h) { memset(&g_instances[i], 0, sizeof(g_instances[i])); break; }
    }
    pthread_mutex_unlock(&g_mutex);
}

static void track_cmd_buf(VkCommandBuffer cmd, void* dk) {
    if (!cmd || !dk) return;
    pthread_mutex_lock(&g_mutex);
    int free_slot = -1;
    for (int i = 0; i < MAX_TRACKED_CMDS; ++i) {
        if (g_cmd_map[i].cmd == cmd) { g_cmd_map[i].dev_key = dk; pthread_mutex_unlock(&g_mutex); return; }
        if (free_slot < 0 && !g_cmd_map[i].cmd) free_slot = i;
    }
    if (free_slot >= 0) { g_cmd_map[free_slot].cmd = cmd; g_cmd_map[free_slot].dev_key = dk; }
    pthread_mutex_unlock(&g_mutex);
}

static void untrack_cmd_buf(VkCommandBuffer cmd) {
    if (!cmd) return;
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_TRACKED_CMDS; ++i) {
        if (g_cmd_map[i].cmd == cmd) { g_cmd_map[i].cmd = VK_NULL_HANDLE; g_cmd_map[i].dev_key = NULL; break; }
    }
    pthread_mutex_unlock(&g_mutex);
}

static bool get_dev(const void* h, DeviceData* out) {
    if (!h) return false;
    bool found = false;
    int first_active = -1;
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (!g_devices[i].key) continue;
        if (first_active < 0) first_active = i;
        if (g_devices[i].key == h) { *out = g_devices[i]; found = true; break; }
    }
    if (!found) {
        void* dk = NULL;
        for (int i = 0; i < MAX_TRACKED_CMDS; ++i) {
            if (g_cmd_map[i].cmd == (VkCommandBuffer)h) { dk = g_cmd_map[i].dev_key; break; }
        }
        if (dk) {
            for (int i = 0; i < MAX_DEVICES; ++i) {
                if (g_devices[i].key == dk) { *out = g_devices[i]; found = true; break; }
            }
        }
    }
    if (!found && first_active >= 0) {
        *out = g_devices[first_active];
        found = true;
    }
    pthread_mutex_unlock(&g_mutex);
    return found;
}

static DeviceData* get_dev_slot_locked(void* k) {
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (g_devices[i].key == k) return &g_devices[i];
    }
    return NULL;
}

static void store_dev(const DeviceData* d) {
    pthread_mutex_lock(&g_mutex);
    int free_slot = -1;
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (g_devices[i].key == d->key) { g_devices[i] = *d; pthread_mutex_unlock(&g_mutex); return; }
        if (free_slot < 0 && !g_devices[i].key) free_slot = i;
    }
    if (free_slot >= 0) g_devices[free_slot] = *d;
    pthread_mutex_unlock(&g_mutex);
}

static void track_image(VkDevice device, VkImage image, VkFormat orig_fmt, const BCnFormatInfo* info) {
    void* dk = (void*)device;
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (!g_bcn_images[i].in_use) {
            memset(&g_bcn_images[i], 0, sizeof(g_bcn_images[i]));
            g_bcn_images[i].in_use = true;
            g_bcn_images[i].dev_key = dk;
            g_bcn_images[i].device = device;
            g_bcn_images[i].image = image;
            g_bcn_images[i].orig_format = orig_fmt;
            g_bcn_images[i].fmt_info = *info;
            break;
        }
    }
    pthread_mutex_unlock(&g_mutex);
}

static bool find_tracked(void* dk, VkImage img, TrackedBCnImage* out) {
    bool found = false;
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (g_bcn_images[i].in_use && g_bcn_images[i].dev_key == dk && g_bcn_images[i].image == img) {
            if (out) *out = g_bcn_images[i];
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&g_mutex);
    return found;
}

static VkImageView get_storage_view(DeviceData* dev, const TrackedBCnImage* img, uint32_t mip, uint32_t layer) {
    pthread_mutex_lock(&g_mutex);
    int slot = -1;
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (g_bcn_images[i].in_use && g_bcn_images[i].dev_key == dev->key && g_bcn_images[i].image == img->image) {
            slot = i;
            for (uint32_t v = 0; v < g_bcn_images[i].view_count; ++v) {
                if (g_bcn_images[i].views[v].mip == mip && g_bcn_images[i].views[v].layer == layer) {
                    VkImageView ex = g_bcn_images[i].views[v].view;
                    pthread_mutex_unlock(&g_mutex);
                    return ex;
                }
            }
            break;
        }
    }
    pthread_mutex_unlock(&g_mutex);
    if (slot < 0 || !dev->create_image_view) return VK_NULL_HANDLE;

    VkImageViewCreateInfo vci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = img->image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = img->fmt_info.storage_format,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, layer, 1 },
    };
    VkImageView view = VK_NULL_HANDLE;
    if (dev->create_image_view(dev->device, &vci, NULL, &view) != VK_SUCCESS) return VK_NULL_HANDLE;

    pthread_mutex_lock(&g_mutex);
    if (g_bcn_images[slot].in_use && g_bcn_images[slot].image == img->image &&
        g_bcn_images[slot].view_count < MAX_CACHED_VIEWS) {
        uint32_t idx = g_bcn_images[slot].view_count++;
        g_bcn_images[slot].views[idx].mip = mip;
        g_bcn_images[slot].views[idx].layer = layer;
        g_bcn_images[slot].views[idx].view = view;
    }
    pthread_mutex_unlock(&g_mutex);
    return view;
}

static bool ensure_pipeline(void* dk, BCnFamily fam, DeviceData* out_dev) {
    if (fam < 0 || fam >= BCN_FAMILY_COUNT) return false;
    pthread_mutex_lock(&g_mutex);
    DeviceData* slot = get_dev_slot_locked(dk);
    if (!slot) { pthread_mutex_unlock(&g_mutex); return false; }
    if (slot->bcn_shared_init && slot->fam_init_done[fam]) {
        *out_dev = *slot;
        bool ok = slot->bcn_shared_ok && (slot->fam_pipe[fam] != VK_NULL_HANDLE);
        pthread_mutex_unlock(&g_mutex);
        return ok;
    }
    DeviceData dev = *slot;
    pthread_mutex_unlock(&g_mutex);

    if (!dev.bcn_shared_init) {
        bool ok = false;
        VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
        VkPipelineLayout pl = VK_NULL_HANDLE;
        VkDescriptorPool dpool = VK_NULL_HANDLE;
        VkPipelineCache pcache = VK_NULL_HANDLE;
        if (dev.create_pipeline_cache) {
            const char *tmp = getenv("TMPDIR");
            char cpath[256];
            snprintf(cpath, sizeof(cpath), "%s/parsnip_bcn_cache_r16.bin", (tmp && tmp[0]) ? tmp : "/data/local/tmp");
            void *init_data = NULL;
            size_t init_sz = 0;
            FILE *cf = fopen(cpath, "rb");
            if (cf) {
                uint8_t hdr[24];
                if (fread(hdr, 1, 24, cf) == 24 && memcmp(hdr, "PBCN", 4) == 0 &&
                    hdr[4] == 16 && memcmp(hdr + 8, dev.pipeline_cache_uuid, VK_UUID_SIZE) == 0) {
                    fseek(cf, 0, SEEK_END);
                    long fsz = ftell(cf);
                    if (fsz > 24 && fsz < 16L * 1024L * 1024L) {
                        init_sz = (size_t)(fsz - 24);
                        init_data = malloc(init_sz);
                        if (init_data) {
                            fseek(cf, 24, SEEK_SET);
                            if (fread(init_data, 1, init_sz, cf) != init_sz) {
                                free(init_data); init_data = NULL; init_sz = 0;
                            }
                        }
                    }
                }
                fclose(cf);
            }
            VkPipelineCacheCreateInfo pcci = {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
                .initialDataSize = init_sz,
                .pInitialData = init_data,
            };
            dev.create_pipeline_cache(dev.device, &pcci, NULL, &pcache);
            free(init_data);
        }
        if (dev.create_dsl && dev.create_pl && dev.create_dpool) {
            VkDescriptorSetLayoutBinding b[2] = {
                { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
                { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
            };
            VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = b };
            VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = sizeof(BCnPushConstants) };
            VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
            VkDescriptorPoolSize ps[3] = {
                { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4096 },
                { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 4096 },
                { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 4096 },
            };
            VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 4096, .poolSizeCount = 3, .pPoolSizes = ps };
            if (dev.create_dsl(dev.device, &dslci, NULL, &dsl) == VK_SUCCESS &&
                dev.create_pl(dev.device, &plci, NULL, &pl) == VK_SUCCESS &&
                dev.create_dpool(dev.device, &dpci, NULL, &dpool) == VK_SUCCESS) {
                ok = true;
            }
        }
        pthread_mutex_lock(&g_mutex);
        slot = get_dev_slot_locked(dk);
        if (slot && !slot->bcn_shared_init) {
            slot->bcn_shared_init = true; slot->bcn_shared_ok = ok;
            slot->bcn_dsl = dsl; slot->bcn_pl = pl; slot->bcn_dpool = dpool; slot->bcn_pcache = pcache;
        }
        if (slot) dev = *slot;
        pthread_mutex_unlock(&g_mutex);
    }
    if (!dev.bcn_shared_ok) return false;

    if (!dev.fam_init_done[fam]) {
        const uint32_t* code = NULL; size_t sz = 0;
        get_family_spv(fam, &code, &sz);
        VkShaderModule sm = VK_NULL_HANDLE;
        VkPipeline pipe = VK_NULL_HANDLE;
        if (code && sz > 0 && dev.create_shader_module && dev.create_compute_pipelines) {
            VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sz, .pCode = code };
            if (dev.create_shader_module(dev.device, &smci, NULL, &sm) == VK_SUCCESS) {
                VkComputePipelineCreateInfo cpci = {
                    .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                    .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main" },
                    .layout = dev.bcn_pl,
                };
                dev.create_compute_pipelines(dev.device, dev.bcn_pcache, 1, &cpci, NULL, &pipe);
            }
        }
        pthread_mutex_lock(&g_mutex);
        slot = get_dev_slot_locked(dk);
        if (slot && !slot->fam_init_done[fam]) {
            slot->fam_init_done[fam] = true; slot->fam_sm[fam] = sm; slot->fam_pipe[fam] = pipe;
        }
        if (slot) *out_dev = *slot;
        pthread_mutex_unlock(&g_mutex);
        return pipe != VK_NULL_HANDLE;
    }
    *out_dev = dev;
    return dev.fam_pipe[fam] != VK_NULL_HANDLE;
}

/* ==================== Wrapped Device Functions ==================== */

static VKAPI_ATTR void VKAPI_CALL bcn_DestroyDevice(VkDevice device, const VkAllocationCallbacks* pAllocator) {
    g_crash_stage = "DestroyDevice";
    void* key = (void*)device;
    DeviceData dev; bool found = false;
    VkImageView orphans[MAX_CACHED_VIEWS * 4]; uint32_t ocount = 0;

    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (g_devices[i].key == key) { dev = g_devices[i]; memset(&g_devices[i], 0, sizeof(g_devices[i])); found = true; break; }
    }
    for (int i = 0; i < MAX_TRACKED_CMDS; ++i) {
        if (g_cmd_map[i].dev_key == key) { g_cmd_map[i].cmd = VK_NULL_HANDLE; g_cmd_map[i].dev_key = NULL; }
    }
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (g_bcn_images[i].in_use && g_bcn_images[i].dev_key == key) {
            for (uint32_t v = 0; v < g_bcn_images[i].view_count && ocount < MAX_CACHED_VIEWS * 4; ++v)
                orphans[ocount++] = g_bcn_images[i].views[v].view;
            memset(&g_bcn_images[i], 0, sizeof(g_bcn_images[i]));
        }
    }
    for (int i = 0; i < MAX_COLOR_IMAGES; ++i) {
        if (g_color_images[i].in_use && g_color_images[i].dev_key == key)
            g_color_images[i].in_use = false;
    }
    pthread_mutex_unlock(&g_mutex);

    if (found) {
        if (dev.destroy_image_view) {
            for (uint32_t v = 0; v < ocount; ++v) dev.destroy_image_view(device, orphans[v], NULL);
            for (uint32_t v = 0; v < MAX_BLIT_VIEWS; ++v)
                if (dev.blit_views[v].in_use && dev.blit_views[v].view)
                    dev.destroy_image_view(device, dev.blit_views[v].view, NULL);
        }
        for (int f = 0; f < BCN_FAMILY_COUNT; ++f) {
            if (dev.fam_pipe[f] && dev.destroy_pipeline) dev.destroy_pipeline(device, dev.fam_pipe[f], NULL);
            if (dev.fam_sm[f] && dev.destroy_shader_module) dev.destroy_shader_module(device, dev.fam_sm[f], NULL);
        }
        if (dev.blit_dpool && dev.destroy_dpool) dev.destroy_dpool(device, dev.blit_dpool, NULL);
        if (dev.blit_pipe && dev.destroy_pipeline) dev.destroy_pipeline(device, dev.blit_pipe, NULL);
        if (dev.blit_sm && dev.destroy_shader_module) dev.destroy_shader_module(device, dev.blit_sm, NULL);
        if (dev.blit_pl && dev.destroy_pl) dev.destroy_pl(device, dev.blit_pl, NULL);
        if (dev.blit_dsl && dev.destroy_dsl) dev.destroy_dsl(device, dev.blit_dsl, NULL);
        if (dev.bcn_pcache) {
            if (dev.get_pipeline_cache_data) {
                size_t csz = 0;
                if (dev.get_pipeline_cache_data(device, dev.bcn_pcache, &csz, NULL) == VK_SUCCESS &&
                    csz > 0 && csz < 16U * 1024U * 1024U) {
                    void *cdata = malloc(csz);
                    if (cdata && dev.get_pipeline_cache_data(device, dev.bcn_pcache, &csz, cdata) == VK_SUCCESS) {
                        const char *tmp = getenv("TMPDIR");
                        char cpath[256];
                        snprintf(cpath, sizeof(cpath), "%s/parsnip_bcn_cache_r16.bin", (tmp && tmp[0]) ? tmp : "/data/local/tmp");
                        FILE *cf = fopen(cpath, "wb");
                        if (cf) {
                            uint8_t hdr[24];
                            memset(hdr, 0, sizeof(hdr));
                            memcpy(hdr, "PBCN", 4);
                            hdr[4] = 16;
                            memcpy(hdr + 8, dev.pipeline_cache_uuid, VK_UUID_SIZE);
                            fwrite(hdr, 1, 24, cf);
                            fwrite(cdata, 1, csz, cf);
                            fclose(cf);
                        }
                    }
                    free(cdata);
                }
            }
            if (dev.destroy_pipeline_cache) dev.destroy_pipeline_cache(device, dev.bcn_pcache, NULL);
        }
        if (dev.bcn_dpool && dev.destroy_dpool) dev.destroy_dpool(device, dev.bcn_dpool, NULL);
        if (dev.bcn_pl && dev.destroy_pl) dev.destroy_pl(device, dev.bcn_pl, NULL);
        if (dev.bcn_dsl && dev.destroy_dsl) dev.destroy_dsl(device, dev.bcn_dsl, NULL);
        if (dev.destroy_device) dev.destroy_device(device, pAllocator);
    }
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_CreateBuffer(
    VkDevice device, const VkBufferCreateInfo* ci, const VkAllocationCallbacks* alloc, VkBuffer* buf) {
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.create_buffer) return VK_ERROR_INITIALIZATION_FAILED;
    if (ci && (ci->usage & VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        VkBufferCreateInfo mod = *ci;
        mod.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        return dev.create_buffer(device, &mod, alloc, buf);
    }
    return dev.create_buffer(device, ci, alloc, buf);
}

static VkSampleCountFlagBits bcn_sanitize_samples(VkSampleCountFlagBits s) {
    if (s != VK_SAMPLE_COUNT_2_BIT) return s;
    const char *env = getenv("PARSNIP_MSAA2X_FALLBACK");
    if (env && strcasecmp(env, "off") == 0) return s;
    if (env && strcasecmp(env, "1x") == 0) return VK_SAMPLE_COUNT_1_BIT;
    return VK_SAMPLE_COUNT_4_BIT; /* default safe remap on Mali */
}

static bool is_blit_rgba_format(VkFormat fmt, VkFormat *out_storage_fmt, bool *out_needs_mutable) {
    switch (fmt) {
    case VK_FORMAT_R8G8B8A8_UNORM:
        *out_storage_fmt = VK_FORMAT_R8G8B8A8_UNORM; *out_needs_mutable = false; return true;
    case VK_FORMAT_R8G8B8A8_SRGB:
        *out_storage_fmt = VK_FORMAT_R8G8B8A8_UNORM; *out_needs_mutable = true; return true;
    case VK_FORMAT_B8G8R8A8_UNORM:
        *out_storage_fmt = VK_FORMAT_B8G8R8A8_UNORM; *out_needs_mutable = false; return true;
    case VK_FORMAT_B8G8R8A8_SRGB:
        *out_storage_fmt = VK_FORMAT_B8G8R8A8_UNORM; *out_needs_mutable = true; return true;
    default:
        return false;
    }
}

static void track_color_image(void *dev_key, VkImage img, VkFormat view_fmt) {
    pthread_mutex_lock(&g_mutex);
    int free_idx = -1;
    for (int i = 0; i < MAX_COLOR_IMAGES; ++i) {
        if (g_color_images[i].in_use && g_color_images[i].dev_key == dev_key && g_color_images[i].image == img) {
            g_color_images[i].view_format = view_fmt;
            pthread_mutex_unlock(&g_mutex);
            return;
        }
        if (!g_color_images[i].in_use && free_idx < 0) free_idx = i;
    }
    if (free_idx >= 0) {
        g_color_images[free_idx].in_use = true;
        g_color_images[free_idx].dev_key = dev_key;
        g_color_images[free_idx].image = img;
        g_color_images[free_idx].view_format = view_fmt;
    }
    pthread_mutex_unlock(&g_mutex);
}

static bool find_tracked_color(void *dev_key, VkImage img, VkFormat *out_fmt) {
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_COLOR_IMAGES; ++i) {
        if (g_color_images[i].in_use && g_color_images[i].dev_key == dev_key && g_color_images[i].image == img) {
            if (out_fmt) *out_fmt = g_color_images[i].view_format;
            pthread_mutex_unlock(&g_mutex);
            return true;
        }
    }
    pthread_mutex_unlock(&g_mutex);
    return false;
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_CreateImage(
    VkDevice device, const VkImageCreateInfo* ci, const VkAllocationCallbacks* alloc, VkImage* img) {
    g_crash_stage = "CreateImage";
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.create_image) return VK_ERROR_INITIALIZATION_FAILED;
    BCnFormatInfo info;
    if (ci && get_bcn_format_info(ci->format, &info)) {
        if (info.family <= 2 && (dev.native_bc_mask & (1u << info.family))) {
            /* Hardware natively supports BC1/BC2/BC3 — pass straight through (4x VRAM savings) */
            return dev.create_image(device, ci, alloc, img);
        }
        VkImageCreateInfo mod = *ci;
        mod.samples = bcn_sanitize_samples(mod.samples);
        mod.format = info.backing_format;
        mod.usage |= VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (info.needs_mutable)
            mod.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
        if (ci->imageType == VK_IMAGE_TYPE_3D)
            mod.flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
        VkResult res = dev.create_image(device, &mod, alloc, img);
        if (res == VK_SUCCESS && img && *img) track_image(device, *img, ci->format, &info);
        return res;
    }
    const char *cb_env = getenv("PARSNIP_COMPUTE_BLIT");
    bool force_cblit = (cb_env && strcmp(cb_env, "1") == 0);
    VkFormat storage_fmt = VK_FORMAT_UNDEFINED;
    bool needs_mutable = false;
    if (force_cblit && ci && is_blit_rgba_format(ci->format, &storage_fmt, &needs_mutable) &&
        ci->imageType == VK_IMAGE_TYPE_2D && ci->samples == VK_SAMPLE_COUNT_1_BIT &&
        (ci->usage & (VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT))) {
        VkImageCreateInfo mod = *ci;
        mod.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        if (ci->usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT)
            mod.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (needs_mutable)
            mod.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
        VkResult res = dev.create_image(device, &mod, alloc, img);
        if (res == VK_SUCCESS && img && *img) track_color_image(dev.key, *img, storage_fmt);
        return res;
    }
    if (ci && ci->samples == VK_SAMPLE_COUNT_2_BIT) {
        VkImageCreateInfo mod = *ci;
        mod.samples = bcn_sanitize_samples(mod.samples);
        if ((ci->usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT) &&
            (ci->format == VK_FORMAT_R8G8B8A8_UNORM || ci->format == VK_FORMAT_R8G8B8A8_SRGB)) {
            mod.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
            if (ci->format == VK_FORMAT_R8G8B8A8_SRGB)
                mod.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
        }
        return dev.create_image(device, &mod, alloc, img);
    }
    if (ci && (ci->format == VK_FORMAT_D32_SFLOAT || ci->format == VK_FORMAT_D16_UNORM)) {
        VkImageCreateInfo mod = *ci;
        mod.samples = bcn_sanitize_samples(mod.samples);
        mod.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        VkResult res = dev.create_image(device, &mod, alloc, img);
        if (res == VK_SUCCESS && img && *img) {
            pthread_mutex_lock(&g_mutex);
            for (int i = 0; i < MAX_DEPTH_IMAGES; ++i) {
                if (!g_depth_images[i].in_use) {
                    g_depth_images[i].in_use = true;
                    g_depth_images[i].dev_key = dev.key;
                    g_depth_images[i].image = *img;
                    g_depth_images[i].format = ci->format;
                    g_depth_images[i].width = ci->extent.width;
                    g_depth_images[i].height = ci->extent.height;
                    break;
                }
            }
            pthread_mutex_unlock(&g_mutex);
        }
        return res;
    }
    return dev.create_image(device, ci, alloc, img);
}

static VKAPI_ATTR void VKAPI_CALL bcn_DestroyImage(VkDevice device, VkImage image, const VkAllocationCallbacks* alloc) {
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.destroy_image) return;
    VkImageView views[MAX_CACHED_VIEWS + MAX_BLIT_VIEWS]; uint32_t vc = 0;
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_DEPTH_IMAGES; ++i) {
        if (g_depth_images[i].in_use && g_depth_images[i].dev_key == dev.key && g_depth_images[i].image == image) {
            g_depth_images[i].in_use = false;
            break;
        }
    }
    for (int i = 0; i < MAX_COLOR_IMAGES; ++i) {
        if (g_color_images[i].in_use && g_color_images[i].dev_key == dev.key && g_color_images[i].image == image) {
            g_color_images[i].in_use = false;
            break;
        }
    }
    DeviceData* dslot = get_dev_slot_locked(dev.key);
    if (dslot) {
        for (uint32_t v = 0; v < MAX_BLIT_VIEWS; ++v) {
            if (dslot->blit_views[v].in_use && dslot->blit_views[v].image == image) {
                if (dslot->blit_views[v].view && vc < MAX_CACHED_VIEWS + MAX_BLIT_VIEWS)
                    views[vc++] = dslot->blit_views[v].view;
                memset(&dslot->blit_views[v], 0, sizeof(dslot->blit_views[v]));
            }
        }
    }
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (g_bcn_images[i].in_use && g_bcn_images[i].dev_key == dev.key && g_bcn_images[i].image == image) {
            for (uint32_t v = 0; v < g_bcn_images[i].view_count && vc < MAX_CACHED_VIEWS + MAX_BLIT_VIEWS; ++v)
                views[vc++] = g_bcn_images[i].views[v].view;
            memset(&g_bcn_images[i], 0, sizeof(g_bcn_images[i]));
            break;
        }
    }
    pthread_mutex_unlock(&g_mutex);
    if (dev.destroy_image_view)
        for (uint32_t v = 0; v < vc; ++v) dev.destroy_image_view(device, views[v], NULL);
    dev.destroy_image(device, image, alloc);
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_CreateImageView(
    VkDevice device, const VkImageViewCreateInfo* ci, const VkAllocationCallbacks* alloc, VkImageView* view) {
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.create_image_view) return VK_ERROR_INITIALIZATION_FAILED;
    TrackedBCnImage img;
    if (ci && find_tracked(dev.key, ci->image, &img)) {
        VkImageViewCreateInfo mod = *ci;
        BCnFormatInfo vi;
        mod.format = get_bcn_format_info(ci->format, &vi) ? vi.backing_format : img.fmt_info.backing_format;
        return dev.create_image_view(device, &mod, alloc, view);
    }
    return dev.create_image_view(device, ci, alloc, view);
}

static void dispatch_region(VkCommandBuffer cmd, DeviceData* dev, const TrackedBCnImage* img,
                            VkBuffer srcBuffer, VkImageLayout dstLayout, const VkBufferImageCopy* reg) {
    uint32_t mip = reg->imageSubresource.mipLevel;
    uint32_t base_layer = reg->imageSubresource.baseArrayLayer;
    uint32_t layer_count = reg->imageSubresource.layerCount ? reg->imageSubresource.layerCount : 1;
    uint32_t w = reg->imageExtent.width, h = reg->imageExtent.height;
    if (w == 0 || h == 0) return;

    uint32_t row_blocks = reg->bufferRowLength ? ((reg->bufferRowLength + 3U) / 4U) : ((w + 3U) / 4U);
    uint32_t slice_blocks = reg->bufferImageHeight ? ((reg->bufferImageHeight + 3U) / 4U) : ((h + 3U) / 4U);
    uint64_t layer_stride = (uint64_t)row_blocks * (uint64_t)slice_blocks * (uint64_t)img->fmt_info.block_bytes;
    VkPipeline pipe = dev->fam_pipe[img->fmt_info.family];
    if (!pipe) return;

    for (uint32_t l = 0; l < layer_count; ++l) {
        uint32_t cur_layer = base_layer + l;
        VkImageView view = get_storage_view(dev, img, mip, cur_layer);
        if (!view) continue;

        VkDescriptorSetAllocateInfo dsai = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = dev->bcn_dpool, .descriptorSetCount = 1, .pSetLayouts = &dev->bcn_dsl,
        };
        VkDescriptorSet dset = VK_NULL_HANDLE;
        if (dev->alloc_dsets(dev->device, &dsai, &dset) != VK_SUCCESS) continue;

        VkDescriptorBufferInfo dbi = { srcBuffer, 0, VK_WHOLE_SIZE };
        VkDescriptorImageInfo dii = { VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet writes[2] = {
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .pImageInfo = &dii },
        };
        dev->update_dsets(dev->device, 2, writes, 0, NULL);

        VkImageMemoryBarrier bar = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
            .oldLayout = dstLayout, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = img->image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, cur_layer, 1 },
        };
        dev->cmd_pipeline_barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                  VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &bar);

        dev->cmd_bind_pipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
        dev->cmd_bind_dsets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, dev->bcn_pl, 0, 1, &dset, 0, NULL);

        BCnPushConstants pc = {
            .src_word_offset = (uint32_t)((reg->bufferOffset + l * layer_stride) / 4ULL),
            .img_width = w, .img_height = h, .row_stride_blocks = row_blocks,
            .dst_offset_x = (uint32_t)reg->imageOffset.x, .dst_offset_y = (uint32_t)reg->imageOffset.y,
            .mode_flags = img->fmt_info.mode_flags,
        };
        dev->cmd_push_constants(cmd, dev->bcn_pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
        uint32_t bx = (w + 3U) / 4U, by = (h + 3U) / 4U;
        if (img->fmt_info.family != BCN_FAMILY_BC6H && img->fmt_info.family != BCN_FAMILY_BC7)
            dev->cmd_dispatch(cmd, (bx + 7U) / 8U, (by + 7U) / 8U, 1);
        else
            dev->cmd_dispatch(cmd, bx, by, 1);

        bar.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        bar.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        bar.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        bar.newLayout = dstLayout;
        dev->cmd_pipeline_barrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                  VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, 1, &bar);
    }
}

static bool mip_priority_enabled(void) {
    const char* env = getenv("PARSNIP_BC_MIP_PRIORITY");
    return !(env && env[0] == '0');
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdCopyBufferToImage(
    VkCommandBuffer cmd, VkBuffer srcBuffer, VkImage dstImage, VkImageLayout dstLayout,
    uint32_t regionCount, const VkBufferImageCopy* pRegions) {
    DeviceData dev;
    if (!get_dev(cmd, &dev)) return;
    TrackedBCnImage img;
    if (!find_tracked(dev.key, dstImage, &img)) {
        if (dev.cmd_copy_buf_to_img) dev.cmd_copy_buf_to_img(cmd, srcBuffer, dstImage, dstLayout, regionCount, pRegions);
        return;
    }
    if (!ensure_pipeline(dev.key, img.fmt_info.family, &dev)) return;
    if (regionCount > 1 && regionCount <= 64 && mip_priority_enabled()) {
        uint32_t order[64];
        for (uint32_t i = 0; i < regionCount; ++i) order[i] = i;
        /* Sort descending by mipLevel so highest/smallest mips decode first */
        for (uint32_t i = 0; i < regionCount; ++i) {
            for (uint32_t j = i + 1; j < regionCount; ++j) {
                if (pRegions[order[j]].imageSubresource.mipLevel >
                    pRegions[order[i]].imageSubresource.mipLevel) {
                    uint32_t tmp = order[i]; order[i] = order[j]; order[j] = tmp;
                }
            }
        }
        for (uint32_t i = 0; i < regionCount; ++i)
            dispatch_region(cmd, &dev, &img, srcBuffer, dstLayout, &pRegions[order[i]]);
        return;
    }
    for (uint32_t r = 0; r < regionCount; ++r) dispatch_region(cmd, &dev, &img, srcBuffer, dstLayout, &pRegions[r]);
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdCopyBufferToImage2(
    VkCommandBuffer cmd, const VkCopyBufferToImageInfo2* info) {
    if (!info) return;
    DeviceData dev;
    if (!get_dev(cmd, &dev)) return;
    TrackedBCnImage img;
    if (!find_tracked(dev.key, info->dstImage, &img)) {
        if (dev.cmd_copy_buf_to_img2) dev.cmd_copy_buf_to_img2(cmd, info);
        else if (dev.cmd_copy_buf_to_img2_khr) dev.cmd_copy_buf_to_img2_khr(cmd, info);
        return;
    }
    if (!ensure_pipeline(dev.key, img.fmt_info.family, &dev)) return;
    uint32_t n = info->regionCount;
    if (n > 1 && n <= 64 && mip_priority_enabled()) {
        uint32_t order[64];
        for (uint32_t i = 0; i < n; ++i) order[i] = i;
        for (uint32_t i = 0; i < n; ++i) {
            for (uint32_t j = i + 1; j < n; ++j) {
                if (info->pRegions[order[j]].imageSubresource.mipLevel >
                    info->pRegions[order[i]].imageSubresource.mipLevel) {
                    uint32_t tmp = order[i]; order[i] = order[j]; order[j] = tmp;
                }
            }
        }
        for (uint32_t i = 0; i < n; ++i) {
            const VkBufferImageCopy2* r2 = &info->pRegions[order[i]];
            VkBufferImageCopy r1 = { r2->bufferOffset, r2->bufferRowLength, r2->bufferImageHeight, r2->imageSubresource, r2->imageOffset, r2->imageExtent };
            dispatch_region(cmd, &dev, &img, info->srcBuffer, info->dstImageLayout, &r1);
        }
        return;
    }
    for (uint32_t r = 0; r < n; ++r) {
        const VkBufferImageCopy2* r2 = &info->pRegions[r];
        VkBufferImageCopy r1 = { r2->bufferOffset, r2->bufferRowLength, r2->bufferImageHeight, r2->imageSubresource, r2->imageOffset, r2->imageExtent };
        dispatch_region(cmd, &dev, &img, info->srcBuffer, info->dstImageLayout, &r1);
    }
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdCopyImage(
    VkCommandBuffer cmd, VkImage srcImage, VkImageLayout srcLayout,
    VkImage dstImage, VkImageLayout dstLayout, uint32_t regionCount, const VkImageCopy* pRegions) {
    DeviceData dev;
    if (!get_dev(cmd, &dev) || !dev.cmd_copy_image) return;
    /* Tracked BCn images are backed by uncompressed Mali images with matching
     * texel dimensions, so image-to-image copies operate directly on the decoded
     * backing images across all mip levels & array layers. */
    dev.cmd_copy_image(cmd, srcImage, srcLayout, dstImage, dstLayout, regionCount, pRegions);
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdCopyImage2(
    VkCommandBuffer cmd, const VkCopyImageInfo2* pCopyImageInfo) {
    DeviceData dev;
    if (!get_dev(cmd, &dev)) return;
    if (dev.cmd_copy_image2) dev.cmd_copy_image2(cmd, pCopyImageInfo);
    else if (dev.cmd_copy_image2_khr) dev.cmd_copy_image2_khr(cmd, pCopyImageInfo);
}

static bool ensure_blit_pipeline(void* dk, DeviceData* out_dev) {
    if (!ensure_pipeline(dk, BCN_FAMILY_BC1, out_dev)) return false;
    pthread_mutex_lock(&g_mutex);
    DeviceData* slot = get_dev_slot_locked(dk);
    if (!slot) { pthread_mutex_unlock(&g_mutex); return false; }
    if (slot->blit_init_done) {
        *out_dev = *slot;
        bool ok = slot->blit_pipe != VK_NULL_HANDLE;
        pthread_mutex_unlock(&g_mutex);
        return ok;
    }
    DeviceData dev = *slot;
    pthread_mutex_unlock(&g_mutex);

    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    VkPipelineLayout pl = VK_NULL_HANDLE;
    VkShaderModule sm = VK_NULL_HANDLE;
    VkPipeline pipe = VK_NULL_HANDLE;
    VkDescriptorPool dpool = VK_NULL_HANDLE;
    VkDescriptorSet dsets[MAX_BLIT_DSETS];
    memset(dsets, 0, sizeof(dsets));

    VkDescriptorSetLayoutBinding b[2] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
    };
    VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = b };
    VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = sizeof(BCnBlitPushConstants) };
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
    VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_bcn_blit_spv), .pCode = g_bcn_blit_spv };
    VkDescriptorPoolSize ps = { .type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = MAX_BLIT_DSETS * 2 };
    VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = MAX_BLIT_DSETS, .poolSizeCount = 1, .pPoolSizes = &ps };

    bool dsets_ok = false;
    if (dev.create_dsl(dev.device, &dslci, NULL, &dsl) == VK_SUCCESS &&
        dev.create_pl(dev.device, &plci, NULL, &pl) == VK_SUCCESS &&
        dev.create_shader_module(dev.device, &smci, NULL, &sm) == VK_SUCCESS &&
        dev.create_dpool(dev.device, &dpci, NULL, &dpool) == VK_SUCCESS) {
        VkDescriptorSetLayout layouts[MAX_BLIT_DSETS];
        for (uint32_t i = 0; i < MAX_BLIT_DSETS; ++i) layouts[i] = dsl;
        VkDescriptorSetAllocateInfo dsai = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = dpool, .descriptorSetCount = MAX_BLIT_DSETS, .pSetLayouts = layouts,
        };
        if (dev.alloc_dsets(dev.device, &dsai, dsets) == VK_SUCCESS) dsets_ok = true;
        VkComputePipelineCreateInfo cpci = {
            .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main" },
            .layout = pl,
        };
        if (dsets_ok)
            dev.create_compute_pipelines(dev.device, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe);
    }

    pthread_mutex_lock(&g_mutex);
    slot = get_dev_slot_locked(dk);
    if (slot && !slot->blit_init_done) {
        slot->blit_init_done = true;
        slot->blit_dsl = dsl; slot->blit_pl = pl; slot->blit_sm = sm; slot->blit_pipe = pipe;
        slot->blit_dpool = dpool;
        memcpy(slot->blit_dsets, dsets, sizeof(dsets));
        slot->blit_dset_idx = 0;
    }
    if (slot) *out_dev = *slot;
    pthread_mutex_unlock(&g_mutex);
    return pipe != VK_NULL_HANDLE && dsets_ok;
}

static VkImageView get_blit_cached_view(DeviceData* dev, VkImage img, uint32_t mip, uint32_t layer, VkFormat fmt) {
    pthread_mutex_lock(&g_mutex);
    DeviceData* slot = get_dev_slot_locked(dev->key);
    if (slot) {
        for (uint32_t i = 0; i < MAX_BLIT_VIEWS; ++i) {
            if (slot->blit_views[i].in_use && slot->blit_views[i].image == img &&
                slot->blit_views[i].mip == mip && slot->blit_views[i].layer == layer &&
                slot->blit_views[i].fmt == fmt) {
                VkImageView v = slot->blit_views[i].view;
                pthread_mutex_unlock(&g_mutex);
                return v;
            }
        }
    }
    pthread_mutex_unlock(&g_mutex);

    VkImageViewCreateInfo vci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmt,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, layer, 1 },
    };
    VkImageView v = VK_NULL_HANDLE;
    if (dev->create_image_view(dev->device, &vci, NULL, &v) != VK_SUCCESS)
        return VK_NULL_HANDLE;

    VkImageView evicted = VK_NULL_HANDLE;
    pthread_mutex_lock(&g_mutex);
    slot = get_dev_slot_locked(dev->key);
    if (slot) {
        uint32_t idx = MAX_BLIT_VIEWS;
        for (uint32_t i = 0; i < MAX_BLIT_VIEWS; ++i) {
            if (!slot->blit_views[i].in_use) { idx = i; break; }
        }
        if (idx == MAX_BLIT_VIEWS) {
            idx = slot->blit_view_next++ % MAX_BLIT_VIEWS;
            evicted = slot->blit_views[idx].view;
        }
        slot->blit_views[idx].in_use = true;
        slot->blit_views[idx].image = img;
        slot->blit_views[idx].mip = mip;
        slot->blit_views[idx].layer = layer;
        slot->blit_views[idx].fmt = fmt;
        slot->blit_views[idx].view = v;
    }
    pthread_mutex_unlock(&g_mutex);
    if (evicted && dev->destroy_image_view)
        dev->destroy_image_view(dev->device, evicted, NULL);
    return v;
}

static void dispatch_bcn_blit(
    VkCommandBuffer cmd, DeviceData* dev,
    VkImage srcImage, VkImageLayout srcLayout, VkFormat src_view_fmt,
    VkImage dstImage, VkImageLayout dstLayout, VkFormat dst_view_fmt,
    const VkImageBlit* reg, VkFilter filter) {
    int32_t dx0 = reg->dstOffsets[0].x, dx1 = reg->dstOffsets[1].x;
    int32_t dy0 = reg->dstOffsets[0].y, dy1 = reg->dstOffsets[1].y;
    int32_t sx0 = reg->srcOffsets[0].x, sx1 = reg->srcOffsets[1].x;
    int32_t sy0 = reg->srcOffsets[0].y, sy1 = reg->srcOffsets[1].y;
    if (dx1 < dx0) { int32_t t = dx0; dx0 = dx1; dx1 = t; t = sx0; sx0 = sx1; sx1 = t; }
    if (dy1 < dy0) { int32_t t = dy0; dy0 = dy1; dy1 = t; t = sy0; sy0 = sy1; sy1 = t; }
    int32_t dw = dx1 - dx0, dh = dy1 - dy0;
    if (dw <= 0 || dh <= 0) return;

    uint32_t layers = reg->srcSubresource.layerCount ? reg->srcSubresource.layerCount : 1;
    for (uint32_t l = 0; l < layers; ++l) {
        VkImageView sv = get_blit_cached_view(dev, srcImage, reg->srcSubresource.mipLevel, reg->srcSubresource.baseArrayLayer + l, src_view_fmt);
        VkImageView dv = get_blit_cached_view(dev, dstImage, reg->dstSubresource.mipLevel, reg->dstSubresource.baseArrayLayer + l, dst_view_fmt);
        if (!sv || !dv) continue;

        VkDescriptorSet dset = VK_NULL_HANDLE;
        pthread_mutex_lock(&g_mutex);
        DeviceData* slot = get_dev_slot_locked(dev->key);
        if (slot) {
            uint32_t idx = slot->blit_dset_idx++ % MAX_BLIT_DSETS;
            dset = slot->blit_dsets[idx];
        }
        pthread_mutex_unlock(&g_mutex);
        if (!dset) continue;

        VkDescriptorImageInfo sii = { VK_NULL_HANDLE, sv, VK_IMAGE_LAYOUT_GENERAL };
        VkDescriptorImageInfo dii = { VK_NULL_HANDLE, dv, VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet w[2] = {
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .pImageInfo = &sii },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .pImageInfo = &dii },
        };
        dev->update_dsets(dev->device, 2, w, 0, NULL);

        VkImageMemoryBarrier b[2] = {
            { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT, .oldLayout = srcLayout, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = srcImage, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, reg->srcSubresource.mipLevel, 1, reg->srcSubresource.baseArrayLayer + l, 1 } },
            { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .oldLayout = dstLayout, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = dstImage, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, reg->dstSubresource.mipLevel, 1, reg->dstSubresource.baseArrayLayer + l, 1 } },
        };
        dev->cmd_pipeline_barrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 2, b);

        dev->cmd_bind_pipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, dev->blit_pipe);
        dev->cmd_bind_dsets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, dev->blit_pl, 0, 1, &dset, 0, NULL);

        BCnBlitPushConstants pc = { sx0, sy0, sx1 - sx0, sy1 - sy0, dx0, dy0, dw, dh, (filter == VK_FILTER_LINEAR) ? 1u : 0u };
        dev->cmd_push_constants(cmd, dev->blit_pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
        dev->cmd_dispatch(cmd, ((uint32_t)dw + 7u) / 8u, ((uint32_t)dh + 7u) / 8u, 1);

        b[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT; b[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
        b[0].oldLayout = VK_IMAGE_LAYOUT_GENERAL; b[0].newLayout = srcLayout;
        b[1].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT; b[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        b[1].oldLayout = VK_IMAGE_LAYOUT_GENERAL; b[1].newLayout = dstLayout;
        dev->cmd_pipeline_barrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 2, b);
    }
}

static bool find_tracked_depth(void* dev_key, VkImage img, TrackedDepthImage* out) {
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_DEPTH_IMAGES; ++i) {
        if (g_depth_images[i].in_use && g_depth_images[i].dev_key == dev_key && g_depth_images[i].image == img) {
            *out = g_depth_images[i];
            pthread_mutex_unlock(&g_mutex);
            return true;
        }
    }
    pthread_mutex_unlock(&g_mutex);
    return false;
}

static bool ensure_depth_blit_pipeline(void* dev_key, DeviceData* dev) {
    if (!ensure_pipeline(dev_key, BCN_FAMILY_BC1, dev)) return false;
    if (dev->depth_blit_init_done) return dev->depth_pipe != VK_NULL_HANDLE;
    if (!dev->cmd_copy_img_to_buf || !dev->create_buffer || !dev->alloc_mem || !dev->bind_buf_mem || !dev->get_buf_mem_reqs)
        return false;

    VkDescriptorSetLayoutBinding binds[2] = {
        { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
    };
    VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = binds };
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    if (dev->create_dsl(dev->device, &dslci, NULL, &dsl) != VK_SUCCESS) return false;

    VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DepthBlitPushConstants) };
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
    VkPipelineLayout pl = VK_NULL_HANDLE;
    if (dev->create_pl(dev->device, &plci, NULL, &pl) != VK_SUCCESS) return false;

    VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(g_bcn_depth_blit_spv), .pCode = g_bcn_depth_blit_spv };
    VkShaderModule sm = VK_NULL_HANDLE;
    if (dev->create_shader_module(dev->device, &smci, NULL, &sm) != VK_SUCCESS) return false;

    VkComputePipelineCreateInfo cpci = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main" },
        .layout = pl,
    };
    VkPipeline pipe = VK_NULL_HANDLE;
    if (dev->create_compute_pipelines(dev->device, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe) != VK_SUCCESS) return false;

    /* 16 MiB scratch buffer (8 MiB src + 8 MiB dst) */
    VkDeviceSize scratch_sz = 16ULL * 1024ULL * 1024ULL;
    VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = scratch_sz, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    VkBuffer sbuf = VK_NULL_HANDLE;
    VkDeviceMemory smem = VK_NULL_HANDLE;
    if (dev->create_buffer(dev->device, &bci, NULL, &sbuf) != VK_SUCCESS) return false;
    VkMemoryRequirements mr;
    dev->get_buf_mem_reqs(dev->device, sbuf, &mr);
    uint32_t mtype = 0;
    for (uint32_t i = 0; i < 32; ++i) { if (mr.memoryTypeBits & (1u << i)) { mtype = i; break; } }
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mtype };
    if (dev->alloc_mem(dev->device, &mai, NULL, &smem) != VK_SUCCESS) return false;
    dev->bind_buf_mem(dev->device, sbuf, smem, 0);

    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (g_devices[i].key == dev_key) {
            g_devices[i].depth_blit_init_done = true;
            g_devices[i].depth_dsl = dsl; g_devices[i].depth_pl = pl;
            g_devices[i].depth_sm = sm; g_devices[i].depth_pipe = pipe;
            g_devices[i].depth_buf = sbuf; g_devices[i].depth_mem = smem;
            g_devices[i].depth_buf_size = scratch_sz;
            *dev = g_devices[i];
            break;
        }
    }
    pthread_mutex_unlock(&g_mutex);
    return true;
}

static bool dispatch_depth_blit(VkCommandBuffer cmd, DeviceData* dev,
                                const TrackedDepthImage* si, VkImageLayout srcLayout,
                                const TrackedDepthImage* di, VkImageLayout dstLayout,
                                const VkImageBlit* reg) {
    uint32_t bpp = (si->format == VK_FORMAT_D16_UNORM) ? 2u : 4u;
    uint32_t sw = si->width >> reg->srcSubresource.mipLevel; if (!sw) sw = 1;
    uint32_t sh = si->height >> reg->srcSubresource.mipLevel; if (!sh) sh = 1;
    int32_t dx0 = reg->dstOffsets[0].x, dy0 = reg->dstOffsets[0].y;
    int32_t dx1 = reg->dstOffsets[1].x, dy1 = reg->dstOffsets[1].y;
    uint32_t dw = (uint32_t)(dx1 > dx0 ? dx1 - dx0 : dx0 - dx1);
    uint32_t dh = (uint32_t)(dy1 > dy0 ? dy1 - dy0 : dy0 - dy1);
    if (!dw || !dh) return true;
    VkDeviceSize src_bytes = (VkDeviceSize)sw * sh * bpp;
    VkDeviceSize dst_bytes = (VkDeviceSize)dw * dh * bpp;
    VkDeviceSize half = dev->depth_buf_size / 2;
    if (src_bytes > half || dst_bytes > half) return false;

    VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dev->bcn_dpool, .descriptorSetCount = 1, .pSetLayouts = &dev->depth_dsl };
    VkDescriptorSet dset = VK_NULL_HANDLE;
    if (dev->alloc_dsets(dev->device, &dsai, &dset) != VK_SUCCESS) return false;
    VkDescriptorBufferInfo bi0 = { dev->depth_buf, 0, half };
    VkDescriptorBufferInfo bi1 = { dev->depth_buf, 0, dev->depth_buf_size };
    VkWriteDescriptorSet ws[2] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi0 },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi1 },
    };
    dev->update_dsets(dev->device, 2, ws, 0, NULL);

    VkBufferImageCopy c2b = { .bufferOffset = 0, .imageSubresource = reg->srcSubresource, .imageExtent = { sw, sh, 1 } };
    dev->cmd_copy_img_to_buf(cmd, si->image, srcLayout, dev->depth_buf, 1, &c2b);

    VkBufferMemoryBarrier bb1 = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .buffer = dev->depth_buf, .offset = 0, .size = half };
    dev->cmd_pipeline_barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 1, &bb1, 0, NULL);

    dev->cmd_bind_pipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, dev->depth_pipe);
    dev->cmd_bind_dsets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, dev->depth_pl, 0, 1, &dset, 0, NULL);
    DepthBlitPushConstants pc = {
        sw, sh,
        reg->srcOffsets[0].x, reg->srcOffsets[0].y,
        reg->srcOffsets[1].x - reg->srcOffsets[0].x, reg->srcOffsets[1].y - reg->srcOffsets[0].y,
        dw, dh,
        (si->format == VK_FORMAT_D16_UNORM) ? 1u : 0u,
        (uint32_t)(half / 4u),
    };
    dev->cmd_push_constants(cmd, dev->depth_pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
    dev->cmd_dispatch(cmd, (dw + 7u) / 8u, (dh + 7u) / 8u, 1);

    VkBufferMemoryBarrier bb2 = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .buffer = dev->depth_buf, .offset = half, .size = half };
    dev->cmd_pipeline_barrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 1, &bb2, 0, NULL);

    VkBufferImageCopy b2i = { .bufferOffset = half, .imageSubresource = reg->dstSubresource, .imageOffset = { dx0 < dx1 ? dx0 : dx1, dy0 < dy1 ? dy0 : dy1, 0 }, .imageExtent = { dw, dh, 1 } };
    dev->cmd_copy_buf_to_img(cmd, dev->depth_buf, di->image, dstLayout, 1, &b2i);
    return true;
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdBlitImage(
    VkCommandBuffer cmd, VkImage srcImage, VkImageLayout srcLayout,
    VkImage dstImage, VkImageLayout dstLayout, uint32_t regionCount,
    const VkImageBlit* pRegions, VkFilter filter) {
    g_crash_stage = "CmdBlitImage";
    DeviceData dev;
    if (!get_dev(cmd, &dev)) return;
    TrackedDepthImage sd, dd;
    if (regionCount > 0 && pRegions && (pRegions[0].srcSubresource.aspectMask == VK_IMAGE_ASPECT_DEPTH_BIT) &&
        find_tracked_depth(dev.key, srcImage, &sd) && find_tracked_depth(dev.key, dstImage, &dd) &&
        sd.format == dd.format && ensure_depth_blit_pipeline(dev.key, &dev)) {
        bool all_ok = true;
        for (uint32_t r = 0; r < regionCount; ++r)
            if (!dispatch_depth_blit(cmd, &dev, &sd, srcLayout, &dd, dstLayout, &pRegions[r])) all_ok = false;
        if (all_ok) return;
    }
    TrackedBCnImage si, di;
    VkFormat sc_fmt = VK_FORMAT_R8G8B8A8_UNORM, dc_fmt = VK_FORMAT_R8G8B8A8_UNORM;
    bool src_bc = find_tracked(dev.key, srcImage, &si);
    bool dst_bc = find_tracked(dev.key, dstImage, &di);
    bool src_col = src_bc ? (sc_fmt = si.fmt_info.storage_format, true) : find_tracked_color(dev.key, srcImage, &sc_fmt);
    bool dst_col = dst_bc ? (dc_fmt = di.fmt_info.storage_format, true) : find_tracked_color(dev.key, dstImage, &dc_fmt);
    bool is_color = (regionCount > 0 && pRegions && (pRegions[0].srcSubresource.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT));
    if (is_color && ((src_col && dst_col) || src_bc || dst_bc) && ensure_blit_pipeline(dev.key, &dev)) {
        for (uint32_t r = 0; r < regionCount; ++r)
            dispatch_bcn_blit(cmd, &dev, srcImage, srcLayout, sc_fmt, dstImage, dstLayout, dc_fmt, &pRegions[r], filter);
        return;
    }
    if (dev.cmd_blit_image)
        dev.cmd_blit_image(cmd, srcImage, srcLayout, dstImage, dstLayout, regionCount, pRegions, filter);
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdBlitImage2(
    VkCommandBuffer cmd, const VkBlitImageInfo2* pBlitImageInfo) {
    if (!pBlitImageInfo) return;
    DeviceData dev;
    if (!get_dev(cmd, &dev)) return;
    TrackedBCnImage si, di;
    VkFormat sc_fmt = VK_FORMAT_R8G8B8A8_UNORM, dc_fmt = VK_FORMAT_R8G8B8A8_UNORM;
    bool src_bc = find_tracked(dev.key, pBlitImageInfo->srcImage, &si);
    bool dst_bc = find_tracked(dev.key, pBlitImageInfo->dstImage, &di);
    bool src_col = src_bc ? (sc_fmt = si.fmt_info.storage_format, true) : find_tracked_color(dev.key, pBlitImageInfo->srcImage, &sc_fmt);
    bool dst_col = dst_bc ? (dc_fmt = di.fmt_info.storage_format, true) : find_tracked_color(dev.key, pBlitImageInfo->dstImage, &dc_fmt);
    bool is_color = (pBlitImageInfo->regionCount > 0 && pBlitImageInfo->pRegions &&
                     (pBlitImageInfo->pRegions[0].srcSubresource.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT));
    if (is_color && ((src_col && dst_col) || src_bc || dst_bc) && ensure_blit_pipeline(dev.key, &dev)) {
        for (uint32_t r = 0; r < pBlitImageInfo->regionCount; ++r) {
            const VkImageBlit2* r2 = &pBlitImageInfo->pRegions[r];
            VkImageBlit r1 = { r2->srcSubresource, { r2->srcOffsets[0], r2->srcOffsets[1] }, r2->dstSubresource, { r2->dstOffsets[0], r2->dstOffsets[1] } };
            dispatch_bcn_blit(cmd, &dev, pBlitImageInfo->srcImage, pBlitImageInfo->srcImageLayout, sc_fmt,
                              pBlitImageInfo->dstImage, pBlitImageInfo->dstImageLayout, dc_fmt, &r1, pBlitImageInfo->filter);
        }
        return;
    }
    if (dev.cmd_blit_image2) dev.cmd_blit_image2(cmd, pBlitImageInfo);
    else if (dev.cmd_blit_image2_khr) dev.cmd_blit_image2_khr(cmd, pBlitImageInfo);
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdCopyImageToBuffer2(
    VkCommandBuffer cmd, const VkCopyImageToBufferInfo2* pCopyImageToBufferInfo) {
    if (!pCopyImageToBufferInfo) return;
    DeviceData dev;
    if (!get_dev(cmd, &dev)) return;
    if (dev.cmd_copy_img_to_buf2) dev.cmd_copy_img_to_buf2(cmd, pCopyImageToBufferInfo);
    else if (dev.cmd_copy_img_to_buf2_khr) dev.cmd_copy_img_to_buf2_khr(cmd, pCopyImageToBufferInfo);
    else if (dev.cmd_copy_img_to_buf && pCopyImageToBufferInfo->regionCount > 0) {
        for (uint32_t r = 0; r < pCopyImageToBufferInfo->regionCount; ++r) {
            const VkBufferImageCopy2 *r2 = &pCopyImageToBufferInfo->pRegions[r];
            VkBufferImageCopy r1 = { r2->bufferOffset, r2->bufferRowLength, r2->bufferImageHeight, r2->imageSubresource, r2->imageOffset, r2->imageExtent };
            dev.cmd_copy_img_to_buf(cmd, pCopyImageToBufferInfo->srcImage, pCopyImageToBufferInfo->srcImageLayout,
                                    pCopyImageToBufferInfo->dstBuffer, 1, &r1);
        }
    }
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdDrawMultiEXT(
    VkCommandBuffer cmd, uint32_t drawCount, const VkMultiDrawInfoEXT* pVertexInfo,
    uint32_t instanceCount, uint32_t firstInstance, uint32_t stride) {
    if (!drawCount || !pVertexInfo) return;
    DeviceData dev;
    if (!get_dev(cmd, &dev) || !dev.cmd_draw) return;
    const uint8_t* p = (const uint8_t*)pVertexInfo;
    for (uint32_t i = 0; i < drawCount; ++i) {
        const VkMultiDrawInfoEXT* info = (const VkMultiDrawInfoEXT*)(p + (size_t)i * stride);
        dev.cmd_draw(cmd, info->vertexCount, instanceCount, info->firstVertex, firstInstance);
    }
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdDrawMultiIndexedEXT(
    VkCommandBuffer cmd, uint32_t drawCount, const VkMultiDrawIndexedInfoEXT* pIndexInfo,
    uint32_t instanceCount, uint32_t firstInstance, uint32_t stride, const int32_t* pVertexOffset) {
    if (!drawCount || !pIndexInfo) return;
    DeviceData dev;
    if (!get_dev(cmd, &dev) || !dev.cmd_draw_indexed) return;
    const uint8_t* p = (const uint8_t*)pIndexInfo;
    for (uint32_t i = 0; i < drawCount; ++i) {
        const VkMultiDrawIndexedInfoEXT* info = (const VkMultiDrawIndexedInfoEXT*)(p + (size_t)i * stride);
        dev.cmd_draw_indexed(cmd, info->indexCount, instanceCount, info->firstIndex,
                             pVertexOffset ? *pVertexOffset : info->vertexOffset, firstInstance);
    }
}

extern void pan_kmod_kbase_bo_pool_purge(void) __attribute__((weak));

static VKAPI_ATTR VkResult VKAPI_CALL bcn_DeviceWaitIdle(VkDevice device) {
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.device_wait_idle) return VK_ERROR_DEVICE_LOST;
    VkResult r = dev.device_wait_idle(device);
    if (pan_kmod_kbase_bo_pool_purge) pan_kmod_kbase_bo_pool_purge();
    return r;
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_CreateSwapchainKHR(
    VkDevice device, const VkSwapchainCreateInfoKHR* pCreateInfo,
    const VkAllocationCallbacks* pAllocator, VkSwapchainKHR* pSwapchain) {
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.create_swapchain) return VK_ERROR_INITIALIZATION_FAILED;
    if (!pCreateInfo) return dev.create_swapchain(device, pCreateInfo, pAllocator, pSwapchain);

    const char* pm = getenv("PARSNIP_PRESENT_MODE");
    if (!pm || !pm[0] || strcasecmp(pm, "auto") == 0)
        return dev.create_swapchain(device, pCreateInfo, pAllocator, pSwapchain);

    VkSwapchainCreateInfoKHR mod = *pCreateInfo;
    bool overridden = false;
    if (strcasecmp(pm, "fifo") == 0) {
        mod.presentMode = VK_PRESENT_MODE_FIFO_KHR; overridden = true;
    } else if (strcasecmp(pm, "mailbox") == 0) {
        mod.presentMode = VK_PRESENT_MODE_MAILBOX_KHR; overridden = true;
    } else if (strcasecmp(pm, "immediate") == 0) {
        mod.presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR; overridden = true;
    }

    VkResult r = dev.create_swapchain(device, &mod, pAllocator, pSwapchain);
    if (r != VK_SUCCESS && overridden && mod.presentMode != VK_PRESENT_MODE_FIFO_KHR) {
        mod.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        r = dev.create_swapchain(device, &mod, pAllocator, pSwapchain);
        if (r != VK_SUCCESS)
            r = dev.create_swapchain(device, pCreateInfo, pAllocator, pSwapchain);
    }
    return r;
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_AllocateCommandBuffers(
    VkDevice device, const VkCommandBufferAllocateInfo* pAllocateInfo, VkCommandBuffer* pCommandBuffers) {
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.alloc_cmd_bufs) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = dev.alloc_cmd_bufs(device, pAllocateInfo, pCommandBuffers);
    if (r == VK_SUCCESS && pAllocateInfo && pCommandBuffers) {
        for (uint32_t i = 0; i < pAllocateInfo->commandBufferCount; ++i)
            track_cmd_buf(pCommandBuffers[i], dev.key);
    }
    return r;
}

static VKAPI_ATTR void VKAPI_CALL bcn_FreeCommandBuffers(
    VkDevice device, VkCommandPool commandPool, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers) {
    DeviceData dev;
    if (pCommandBuffers) {
        for (uint32_t i = 0; i < commandBufferCount; ++i)
            untrack_cmd_buf(pCommandBuffers[i]);
    }
    if (get_dev(device, &dev) && dev.free_cmd_bufs)
        dev.free_cmd_bufs(device, commandPool, commandBufferCount, pCommandBuffers);
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_AllocateMemory(
    VkDevice device, const VkMemoryAllocateInfo* ai, const VkAllocationCallbacks* alloc, VkDeviceMemory* mem) {
    g_crash_stage = "AllocateMemory";
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.alloc_mem) return VK_ERROR_OUT_OF_HOST_MEMORY;
    return dev.alloc_mem(device, ai, alloc, mem);
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_MapMemory(
    VkDevice device, VkDeviceMemory mem, VkDeviceSize off, VkDeviceSize sz, VkMemoryMapFlags fl, void** pp) {
    g_crash_stage = "MapMemory";
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.map_mem) return VK_ERROR_MEMORY_MAP_FAILED;
    return dev.map_mem(device, mem, off, sz, fl, pp);
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_FlushMappedMemoryRanges(
    VkDevice device, uint32_t cnt, const VkMappedMemoryRange* ranges) {
    g_crash_stage = "FlushMappedMemoryRanges";
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.flush_mem) return VK_SUCCESS;
    return dev.flush_mem(device, cnt, ranges);
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_CreateGraphicsPipelines(
    VkDevice device, VkPipelineCache pc, uint32_t cnt, const VkGraphicsPipelineCreateInfo* cis,
    const VkAllocationCallbacks* alloc, VkPipeline* pipes) {
    g_crash_stage = "CreateGraphicsPipelines";
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.create_gfx_pipelines) return VK_ERROR_INITIALIZATION_FAILED;
    return dev.create_gfx_pipelines(device, pc, cnt, cis, alloc, pipes);
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_CreateComputePipelines(
    VkDevice device, VkPipelineCache pc, uint32_t cnt, const VkComputePipelineCreateInfo* cis,
    const VkAllocationCallbacks* alloc, VkPipeline* pipes) {
    g_crash_stage = "CreateComputePipelines";
    DeviceData dev;
    if (!get_dev(device, &dev) || !dev.create_compute_pipelines) return VK_ERROR_INITIALIZATION_FAILED;
    return dev.create_compute_pipelines(device, pc, cnt, cis, alloc, pipes);
}

static VKAPI_ATTR void VKAPI_CALL bcn_UpdateDescriptorSets(
    VkDevice device, uint32_t wc, const VkWriteDescriptorSet* ws, uint32_t cc, const VkCopyDescriptorSet* cs) {
    g_crash_stage = "UpdateDescriptorSets";
    DeviceData dev;
    if (get_dev(device, &dev) && dev.update_dsets) dev.update_dsets(device, wc, ws, cc, cs);
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdDraw(
    VkCommandBuffer cmd, uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) {
    g_crash_stage = "CmdDraw";
    DeviceData dev;
    if (get_dev(cmd, &dev) && dev.cmd_draw) dev.cmd_draw(cmd, vc, ic, fv, fi);
}

static VKAPI_ATTR void VKAPI_CALL bcn_CmdDrawIndexed(
    VkCommandBuffer cmd, uint32_t idx, uint32_t ic, uint32_t fi, int32_t vo, uint32_t finst) {
    g_crash_stage = "CmdDrawIndexed";
    DeviceData dev;
    if (get_dev(cmd, &dev) && dev.cmd_draw_indexed) dev.cmd_draw_indexed(cmd, idx, ic, fi, vo, finst);
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_QueueSubmit(
    VkQueue queue, uint32_t sc, const VkSubmitInfo* sis, VkFence fence) {
    g_crash_stage = "QueueSubmit";
    DeviceData dev;
    if (!get_dev(queue, &dev) || !dev.queue_submit) return VK_ERROR_DEVICE_LOST;
    return dev.queue_submit(queue, sc, sis, fence);
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_QueuePresentKHR(
    VkQueue queue, const VkPresentInfoKHR* pi) {
    g_crash_stage = "QueuePresentKHR";
    DeviceData dev;
    if (!get_dev(queue, &dev) || !dev.queue_present) return VK_ERROR_DEVICE_LOST;
    return dev.queue_present(queue, pi);
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL bcn_GetDeviceProcAddr(VkDevice device, const char* pName) {
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)bcn_GetDeviceProcAddr;
    if (strcmp(pName, "vkDestroyDevice") == 0) return (PFN_vkVoidFunction)bcn_DestroyDevice;
    if (strcmp(pName, "vkDeviceWaitIdle") == 0) return (PFN_vkVoidFunction)bcn_DeviceWaitIdle;
    if (strcmp(pName, "vkCreateSwapchainKHR") == 0) return (PFN_vkVoidFunction)bcn_CreateSwapchainKHR;
    if (strcmp(pName, "vkAllocateCommandBuffers") == 0) return (PFN_vkVoidFunction)bcn_AllocateCommandBuffers;
    if (strcmp(pName, "vkFreeCommandBuffers") == 0) return (PFN_vkVoidFunction)bcn_FreeCommandBuffers;
    if (strcmp(pName, "vkAllocateMemory") == 0) return (PFN_vkVoidFunction)bcn_AllocateMemory;
    if (strcmp(pName, "vkMapMemory") == 0) return (PFN_vkVoidFunction)bcn_MapMemory;
    if (strcmp(pName, "vkFlushMappedMemoryRanges") == 0) return (PFN_vkVoidFunction)bcn_FlushMappedMemoryRanges;
    if (strcmp(pName, "vkCreateGraphicsPipelines") == 0) return (PFN_vkVoidFunction)bcn_CreateGraphicsPipelines;
    if (strcmp(pName, "vkCreateComputePipelines") == 0) return (PFN_vkVoidFunction)bcn_CreateComputePipelines;
    if (strcmp(pName, "vkUpdateDescriptorSets") == 0) return (PFN_vkVoidFunction)bcn_UpdateDescriptorSets;
    if (strcmp(pName, "vkCmdDraw") == 0) return (PFN_vkVoidFunction)bcn_CmdDraw;
    if (strcmp(pName, "vkCmdDrawIndexed") == 0) return (PFN_vkVoidFunction)bcn_CmdDrawIndexed;
    if (strcmp(pName, "vkQueueSubmit") == 0) return (PFN_vkVoidFunction)bcn_QueueSubmit;
    if (strcmp(pName, "vkQueuePresentKHR") == 0) return (PFN_vkVoidFunction)bcn_QueuePresentKHR;
    if (strcmp(pName, "vkCreateBuffer") == 0) return (PFN_vkVoidFunction)bcn_CreateBuffer;
    if (strcmp(pName, "vkCreateImage") == 0) return (PFN_vkVoidFunction)bcn_CreateImage;
    if (strcmp(pName, "vkDestroyImage") == 0) return (PFN_vkVoidFunction)bcn_DestroyImage;
    if (strcmp(pName, "vkCreateImageView") == 0) return (PFN_vkVoidFunction)bcn_CreateImageView;
    if (strcmp(pName, "vkCmdCopyBufferToImage") == 0) return (PFN_vkVoidFunction)bcn_CmdCopyBufferToImage;
    if (strcmp(pName, "vkCmdCopyBufferToImage2") == 0 || strcmp(pName, "vkCmdCopyBufferToImage2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_CmdCopyBufferToImage2;
    if (strcmp(pName, "vkCmdCopyImage") == 0) return (PFN_vkVoidFunction)bcn_CmdCopyImage;
    if (strcmp(pName, "vkCmdCopyImage2") == 0 || strcmp(pName, "vkCmdCopyImage2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_CmdCopyImage2;
    if (strcmp(pName, "vkCmdBlitImage") == 0) return (PFN_vkVoidFunction)bcn_CmdBlitImage;
    if (strcmp(pName, "vkCmdBlitImage2") == 0 || strcmp(pName, "vkCmdBlitImage2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_CmdBlitImage2;
    if (strcmp(pName, "vkCmdCopyImageToBuffer2") == 0 || strcmp(pName, "vkCmdCopyImageToBuffer2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_CmdCopyImageToBuffer2;
    if (strcmp(pName, "vkCmdDrawMultiEXT") == 0) return (PFN_vkVoidFunction)bcn_CmdDrawMultiEXT;
    if (strcmp(pName, "vkCmdDrawMultiIndexedEXT") == 0) return (PFN_vkVoidFunction)bcn_CmdDrawMultiIndexedEXT;
    DeviceData dev;
    if (get_dev(device, &dev) && dev.next_gdpa) return dev.next_gdpa(device, pName);
    return NULL;
}

/* ==================== Wrapped Instance Functions ==================== */

static void patch_f2(VkPhysicalDeviceFeatures2* f2) {
    if (!f2) return;
    f2->features.textureCompressionBC = VK_TRUE;
    for (VkBaseOutStructure* n = (VkBaseOutStructure*)f2->pNext; n; n = n->pNext) {
        if (n->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_FEATURES_EXT)
            ((VkPhysicalDeviceMultiDrawFeaturesEXT*)n)->multiDraw = VK_TRUE;
    }
}

static void apply_parsnip_spoof(VkPhysicalDeviceProperties* p) {
    if (!p) return;
    const char* spoof = getenv("PARSNIP_SPOOF");
    if (!spoof || !spoof[0]) {
        if (!strstr(p->deviceName, "Parsnip")) {
            size_t len = strlen(p->deviceName);
            const char* tag = " (Parsnip)";
            if (len + strlen(tag) < VK_MAX_PHYSICAL_DEVICE_NAME_SIZE) {
                strcat(p->deviceName, tag);
            }
        }
        return;
    }
    if (strcasecmp(spoof, "amd") == 0) {
        p->vendorID = 0x1002;
        p->deviceID = 0x73DF;
        strncpy(p->deviceName, "AMD Radeon RX 6700 XT (Parsnip)", VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);
        p->deviceName[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1] = '\0';
    } else if (strcasecmp(spoof, "nvidia") == 0) {
        p->vendorID = 0x10DE;
        p->deviceID = 0x2484;
        strncpy(p->deviceName, "NVIDIA GeForce RTX 3070 (Parsnip)", VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);
        p->deviceName[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1] = '\0';
    } else if (strcasecmp(spoof, "adreno") == 0) {
        p->vendorID = 0x5143;
        p->deviceID = 0x07400001;
        strncpy(p->deviceName, "Adreno (TM) 740 (Parsnip)", VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);
        p->deviceName[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1] = '\0';
    }
}

static void patch_p2(VkPhysicalDeviceProperties2* p2) {
    if (!p2) return;
    apply_parsnip_spoof(&p2->properties);
    for (VkBaseOutStructure* n = (VkBaseOutStructure*)p2->pNext; n; n = n->pNext) {
        if (n->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_PROPERTIES_EXT) {
            VkPhysicalDeviceMultiDrawPropertiesEXT* md = (VkPhysicalDeviceMultiDrawPropertiesEXT*)n;
            if (md->maxMultiDrawCount == 0) md->maxMultiDrawCount = 2048;
        }
    }
}

static void patch_fmt_props(VkFormat fmt, VkFormatProperties* fp) {
    BCnFormatInfo info;
    if (!fp || !get_bcn_format_info(fmt, &info)) return;
    fp->optimalTilingFeatures |=
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
}

static VKAPI_ATTR VkResult VKAPI_CALL bcn_EnumerateDeviceExtensionProperties(
    VkPhysicalDevice phys, const char* pLayerName, uint32_t* pCount, VkExtensionProperties* pProps) {
    g_crash_stage = "EnumerateDeviceExtensionProperties";
    InstanceData inst;
    if (!get_inst(phys, &inst) || !inst.enum_dev_exts) return VK_ERROR_INITIALIZATION_FAILED;
    if (pLayerName != NULL) return inst.enum_dev_exts(phys, pLayerName, pCount, pProps);

    uint32_t dc = 0;
    VkResult res = inst.enum_dev_exts(phys, NULL, &dc, NULL);
    if (res != VK_SUCCESS) return res;
    VkExtensionProperties* exts = dc ? (VkExtensionProperties*)malloc(sizeof(VkExtensionProperties) * dc) : NULL;
    if (dc && !exts) return VK_ERROR_OUT_OF_HOST_MEMORY;
    if (dc) {
        res = inst.enum_dev_exts(phys, NULL, &dc, exts);
        if (res != VK_SUCCESS && res != VK_INCOMPLETE) { free(exts); return res; }
    }
    bool has_md = false;
    for (uint32_t i = 0; i < dc; ++i)
        if (strcmp(exts[i].extensionName, VK_EXT_MULTI_DRAW_EXTENSION_NAME) == 0) { has_md = true; break; }
    uint32_t total = dc + (has_md ? 0u : 1u);
    if (!pProps) { *pCount = total; free(exts); return VK_SUCCESS; }
    uint32_t cap = *pCount;
    uint32_t copy = dc < cap ? dc : cap;
    if (copy) memcpy(pProps, exts, sizeof(VkExtensionProperties) * copy);
    uint32_t written = copy;
    if (!has_md && written < cap) {
        memset(&pProps[written], 0, sizeof(VkExtensionProperties));
        strncpy(pProps[written].extensionName, VK_EXT_MULTI_DRAW_EXTENSION_NAME, VK_MAX_EXTENSION_NAME_SIZE - 1);
        pProps[written].specVersion = 1;
        written++;
    }
    *pCount = written;
    free(exts);
    return (written < total) ? VK_INCOMPLETE : VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL bcn_GetPhysicalDeviceFeatures(VkPhysicalDevice phys, VkPhysicalDeviceFeatures* f) {
    InstanceData inst;
    if (get_inst(phys, &inst) && inst.get_phys_features) inst.get_phys_features(phys, f);
    if (f) f->textureCompressionBC = VK_TRUE;
}

static VKAPI_ATTR void VKAPI_CALL bcn_GetPhysicalDeviceFeatures2(VkPhysicalDevice phys, VkPhysicalDeviceFeatures2* f) {
    InstanceData inst;
    if (get_inst(phys, &inst) && inst.get_phys_features2) inst.get_phys_features2(phys, f);
    patch_f2(f);
}

static VKAPI_ATTR void VKAPI_CALL bcn_GetPhysicalDeviceProperties(VkPhysicalDevice phys, VkPhysicalDeviceProperties* p) {
    g_crash_stage = "GetPhysicalDeviceProperties";
    InstanceData inst;
    if (get_inst(phys, &inst) && inst.get_phys_props) inst.get_phys_props(phys, p);
    apply_parsnip_spoof(p);
    parsnip_update_gpu_info(p);
}

static VKAPI_ATTR void VKAPI_CALL bcn_GetPhysicalDeviceProperties2(VkPhysicalDevice phys, VkPhysicalDeviceProperties2* p) {
    g_crash_stage = "GetPhysicalDeviceProperties2";
    InstanceData inst;
    if (get_inst(phys, &inst) && inst.get_phys_props2) inst.get_phys_props2(phys, p);
    patch_p2(p);
    if (p) parsnip_update_gpu_info(&p->properties);
}

static VKAPI_ATTR void VKAPI_CALL bcn_GetPhysicalDeviceFormatProperties(VkPhysicalDevice phys, VkFormat fmt, VkFormatProperties* fp) {
    InstanceData inst;
    if (get_inst(phys, &inst) && inst.get_phys_fmt_props) inst.get_phys_fmt_props(phys, fmt, fp);
    patch_fmt_props(fmt, fp);
}

static VKAPI_ATTR void VKAPI_CALL bcn_GetPhysicalDeviceFormatProperties2(VkPhysicalDevice phys, VkFormat fmt, VkFormatProperties2* fp) {
    InstanceData inst;
    if (get_inst(phys, &inst) && inst.get_phys_fmt_props2) inst.get_phys_fmt_props2(phys, fmt, fp);
    if (fp) patch_fmt_props(fmt, &fp->formatProperties);
}

static void parsnip_log_session(VkPhysicalDevice phys, const InstanceData *inst);

static VKAPI_ATTR VkResult VKAPI_CALL bcn_CreateDevice(
    VkPhysicalDevice phys, const VkDeviceCreateInfo* ci, const VkAllocationCallbacks* alloc, VkDevice* pDev) {
    g_crash_stage = "CreateDevice";
    InstanceData inst;
    if (!get_inst(phys, &inst) || !inst.create_device) return VK_ERROR_INITIALIZATION_FAILED;

    VkDeviceCreateInfo mod = *ci;
    VkPhysicalDeviceFeatures mod_f;
    if (ci->pEnabledFeatures && ci->pEnabledFeatures->textureCompressionBC == VK_TRUE) {
        mod_f = *ci->pEnabledFeatures;
        mod_f.textureCompressionBC = VK_FALSE;
        mod.pEnabledFeatures = &mod_f;
    }
    VkPhysicalDeviceFeatures2* patched[8]; int pcnt = 0;
    for (VkBaseOutStructure* n = (VkBaseOutStructure*)ci->pNext; n; n = n->pNext) {
        if (n->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) {
            VkPhysicalDeviceFeatures2* f2 = (VkPhysicalDeviceFeatures2*)n;
            if (f2->features.textureCompressionBC == VK_TRUE && pcnt < 8) {
                f2->features.textureCompressionBC = VK_FALSE;
                patched[pcnt++] = f2;
            }
        }
    }
    const char** fexts = NULL; uint32_t fc = 0;
    if (ci->enabledExtensionCount && ci->ppEnabledExtensionNames) {
        fexts = (const char**)malloc(sizeof(const char*) * ci->enabledExtensionCount);
        for (uint32_t i = 0; i < ci->enabledExtensionCount; ++i) {
            const char* e = ci->ppEnabledExtensionNames[i];
            if (!e || strcmp(e, VK_EXT_MULTI_DRAW_EXTENSION_NAME) == 0) continue;
            fexts[fc++] = e;
        }
        mod.enabledExtensionCount = fc;
        mod.ppEnabledExtensionNames = fexts;
    }

    VkResult res = inst.create_device(phys, &mod, alloc, pDev);
    free(fexts);
    for (int i = 0; i < pcnt; ++i) patched[i]->features.textureCompressionBC = VK_TRUE;

    if (res == VK_SUCCESS && pDev && *pDev) {
        VkDevice d = *pDev;
        PFN_vkGetDeviceProcAddr gdpa = inst.next_gdpa_inst;
        DeviceData dev;
        memset(&dev, 0, sizeof(dev));
        dev.key = (void*)d; dev.device = d; dev.next_gdpa = gdpa;
        dev.destroy_device = (PFN_vkDestroyDevice)gdpa(d, "vkDestroyDevice");
        dev.cmd_draw = (PFN_vkCmdDraw)gdpa(d, "vkCmdDraw");
        dev.cmd_draw_indexed = (PFN_vkCmdDrawIndexed)gdpa(d, "vkCmdDrawIndexed");
        dev.create_buffer = (PFN_vkCreateBuffer)gdpa(d, "vkCreateBuffer");
        dev.destroy_buffer = (PFN_vkDestroyBuffer)gdpa(d, "vkDestroyBuffer");
        dev.get_buf_mem_reqs = (PFN_vkGetBufferMemoryRequirements)gdpa(d, "vkGetBufferMemoryRequirements");
        dev.alloc_mem = (PFN_vkAllocateMemory)gdpa(d, "vkAllocateMemory");
        dev.free_mem = (PFN_vkFreeMemory)gdpa(d, "vkFreeMemory");
        dev.map_mem = (PFN_vkMapMemory)gdpa(d, "vkMapMemory");
        dev.flush_mem = (PFN_vkFlushMappedMemoryRanges)gdpa(d, "vkFlushMappedMemoryRanges");
        dev.create_gfx_pipelines = (PFN_vkCreateGraphicsPipelines)gdpa(d, "vkCreateGraphicsPipelines");
        dev.queue_submit = (PFN_vkQueueSubmit)gdpa(d, "vkQueueSubmit");
        dev.queue_present = (PFN_vkQueuePresentKHR)gdpa(d, "vkQueuePresentKHR");
        dev.bind_buf_mem = (PFN_vkBindBufferMemory)gdpa(d, "vkBindBufferMemory");
        dev.cmd_copy_img_to_buf = (PFN_vkCmdCopyImageToBuffer)gdpa(d, "vkCmdCopyImageToBuffer");
        dev.cmd_copy_img_to_buf2 = (PFN_vkCmdCopyImageToBuffer2)gdpa(d, "vkCmdCopyImageToBuffer2");
        dev.cmd_copy_img_to_buf2_khr = (PFN_vkCmdCopyImageToBuffer2KHR)gdpa(d, "vkCmdCopyImageToBuffer2KHR");
        dev.create_pipeline_cache = (PFN_vkCreatePipelineCache)gdpa(d, "vkCreatePipelineCache");
        dev.destroy_pipeline_cache = (PFN_vkDestroyPipelineCache)gdpa(d, "vkDestroyPipelineCache");
        dev.get_pipeline_cache_data = (PFN_vkGetPipelineCacheData)gdpa(d, "vkGetPipelineCacheData");
        if (inst.get_phys_props) {
            VkPhysicalDeviceProperties pp;
            memset(&pp, 0, sizeof(pp));
            inst.get_phys_props(phys, &pp);
            memcpy(dev.pipeline_cache_uuid, pp.pipelineCacheUUID, VK_UUID_SIZE);
            apply_parsnip_spoof(&pp);
            parsnip_update_gpu_info(&pp);
        }
        dev.create_image = (PFN_vkCreateImage)gdpa(d, "vkCreateImage");
        dev.destroy_image = (PFN_vkDestroyImage)gdpa(d, "vkDestroyImage");
        dev.create_image_view = (PFN_vkCreateImageView)gdpa(d, "vkCreateImageView");
        dev.destroy_image_view = (PFN_vkDestroyImageView)gdpa(d, "vkDestroyImageView");
        dev.create_shader_module = (PFN_vkCreateShaderModule)gdpa(d, "vkCreateShaderModule");
        dev.destroy_shader_module = (PFN_vkDestroyShaderModule)gdpa(d, "vkDestroyShaderModule");
        dev.create_dsl = (PFN_vkCreateDescriptorSetLayout)gdpa(d, "vkCreateDescriptorSetLayout");
        dev.destroy_dsl = (PFN_vkDestroyDescriptorSetLayout)gdpa(d, "vkDestroyDescriptorSetLayout");
        dev.create_pl = (PFN_vkCreatePipelineLayout)gdpa(d, "vkCreatePipelineLayout");
        dev.destroy_pl = (PFN_vkDestroyPipelineLayout)gdpa(d, "vkDestroyPipelineLayout");
        dev.create_compute_pipelines = (PFN_vkCreateComputePipelines)gdpa(d, "vkCreateComputePipelines");
        dev.destroy_pipeline = (PFN_vkDestroyPipeline)gdpa(d, "vkDestroyPipeline");
        dev.create_dpool = (PFN_vkCreateDescriptorPool)gdpa(d, "vkCreateDescriptorPool");
        dev.destroy_dpool = (PFN_vkDestroyDescriptorPool)gdpa(d, "vkDestroyDescriptorPool");
        dev.alloc_dsets = (PFN_vkAllocateDescriptorSets)gdpa(d, "vkAllocateDescriptorSets");
        dev.update_dsets = (PFN_vkUpdateDescriptorSets)gdpa(d, "vkUpdateDescriptorSets");
        dev.cmd_bind_pipeline = (PFN_vkCmdBindPipeline)gdpa(d, "vkCmdBindPipeline");
        dev.cmd_bind_dsets = (PFN_vkCmdBindDescriptorSets)gdpa(d, "vkCmdBindDescriptorSets");
        dev.cmd_push_constants = (PFN_vkCmdPushConstants)gdpa(d, "vkCmdPushConstants");
        dev.cmd_dispatch = (PFN_vkCmdDispatch)gdpa(d, "vkCmdDispatch");
        dev.cmd_pipeline_barrier = (PFN_vkCmdPipelineBarrier)gdpa(d, "vkCmdPipelineBarrier");
        dev.cmd_copy_buf_to_img = (PFN_vkCmdCopyBufferToImage)gdpa(d, "vkCmdCopyBufferToImage");
        dev.cmd_copy_buf_to_img2 = (PFN_vkCmdCopyBufferToImage2)gdpa(d, "vkCmdCopyBufferToImage2");
        dev.cmd_copy_buf_to_img2_khr = (PFN_vkCmdCopyBufferToImage2KHR)gdpa(d, "vkCmdCopyBufferToImage2KHR");
        dev.cmd_copy_image = (PFN_vkCmdCopyImage)gdpa(d, "vkCmdCopyImage");
        dev.cmd_copy_image2 = (PFN_vkCmdCopyImage2)gdpa(d, "vkCmdCopyImage2");
        dev.cmd_copy_image2_khr = (PFN_vkCmdCopyImage2KHR)gdpa(d, "vkCmdCopyImage2KHR");
        dev.cmd_blit_image = (PFN_vkCmdBlitImage)gdpa(d, "vkCmdBlitImage");
        dev.cmd_blit_image2 = (PFN_vkCmdBlitImage2)gdpa(d, "vkCmdBlitImage2");
        dev.cmd_blit_image2_khr = (PFN_vkCmdBlitImage2KHR)gdpa(d, "vkCmdBlitImage2KHR");
        dev.device_wait_idle = (PFN_vkDeviceWaitIdle)gdpa(d, "vkDeviceWaitIdle");
        dev.create_swapchain = (PFN_vkCreateSwapchainKHR)gdpa(d, "vkCreateSwapchainKHR");
        dev.alloc_cmd_bufs = (PFN_vkAllocateCommandBuffers)gdpa(d, "vkAllocateCommandBuffers");
        dev.free_cmd_bufs = (PFN_vkFreeCommandBuffers)gdpa(d, "vkFreeCommandBuffers");

        /* Smart Native BC1-BC3 detection: ONLY pass through if underlying HW genuinely reports
         * textureCompressionBC == VK_TRUE AND SAMPLED_IMAGE_BIT (unless PARSNIP_BC_FORCE_EMU=1) */
        const char* force_emu = getenv("PARSNIP_BC_FORCE_EMU");
        bool hw_has_bc = false;
        if ((!force_emu || strcmp(force_emu, "1") != 0) && inst.get_phys_features) {
            VkPhysicalDeviceFeatures hw_f;
            memset(&hw_f, 0, sizeof(hw_f));
            inst.get_phys_features(phys, &hw_f);
            hw_has_bc = (hw_f.textureCompressionBC == VK_TRUE);
        }
        if (hw_has_bc && inst.get_phys_fmt_props) {
            const VkFormat probe[3] = {
                VK_FORMAT_BC1_RGBA_UNORM_BLOCK,
                VK_FORMAT_BC2_UNORM_BLOCK,
                VK_FORMAT_BC3_UNORM_BLOCK,
            };
            for (int f = 0; f < 3; ++f) {
                VkFormatProperties fp;
                memset(&fp, 0, sizeof(fp));
                inst.get_phys_fmt_props(phys, probe[f], &fp);
                if (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)
                    dev.native_bc_mask |= (1u << f);
            }
        }
        store_dev(&dev);
        parsnip_log_session(phys, &inst);
    }
    return res;
}

static __thread int g_bcn_gipa_depth = 0;

static VKAPI_ATTR VkResult VKAPI_CALL bcn_CreateInstance(
    const VkInstanceCreateInfo* ci, const VkAllocationCallbacks* alloc, VkInstance* pInst) {
    g_crash_stage = "CreateInstance";
    if (!g_real_create_instance) return VK_ERROR_INITIALIZATION_FAILED;
    g_bcn_gipa_depth++;
    VkResult res = g_real_create_instance(ci, alloc, pInst);
    if (res == VK_SUCCESS && pInst && *pInst) {
        VkInstance inst = *pInst;
        InstanceData d;
        memset(&d, 0, sizeof(d));
        d.key = (void*)inst;
        d.next_gipa = g_real_gipa;
        d.next_gdpa_inst = (PFN_vkGetDeviceProcAddr)g_real_gipa(inst, "vkGetDeviceProcAddr");
        d.destroy_instance = (PFN_vkDestroyInstance)g_real_gipa(inst, "vkDestroyInstance");
        d.enum_dev_exts = (PFN_vkEnumerateDeviceExtensionProperties)g_real_gipa(inst, "vkEnumerateDeviceExtensionProperties");
        d.create_device = (PFN_vkCreateDevice)g_real_gipa(inst, "vkCreateDevice");
        d.get_phys_features = (PFN_vkGetPhysicalDeviceFeatures)g_real_gipa(inst, "vkGetPhysicalDeviceFeatures");
        d.get_phys_features2 = (PFN_vkGetPhysicalDeviceFeatures2)g_real_gipa(inst, "vkGetPhysicalDeviceFeatures2");
        d.get_phys_features2_khr = (PFN_vkGetPhysicalDeviceFeatures2KHR)g_real_gipa(inst, "vkGetPhysicalDeviceFeatures2KHR");
        d.get_phys_props = (PFN_vkGetPhysicalDeviceProperties)g_real_gipa(inst, "vkGetPhysicalDeviceProperties");
        d.get_phys_props2 = (PFN_vkGetPhysicalDeviceProperties2)g_real_gipa(inst, "vkGetPhysicalDeviceProperties2");
        d.get_phys_props2_khr = (PFN_vkGetPhysicalDeviceProperties2KHR)g_real_gipa(inst, "vkGetPhysicalDeviceProperties2KHR");
        d.get_phys_fmt_props = (PFN_vkGetPhysicalDeviceFormatProperties)g_real_gipa(inst, "vkGetPhysicalDeviceFormatProperties");
        d.get_phys_fmt_props2 = (PFN_vkGetPhysicalDeviceFormatProperties2)g_real_gipa(inst, "vkGetPhysicalDeviceFormatProperties2");
        d.get_phys_fmt_props2_khr = (PFN_vkGetPhysicalDeviceFormatProperties2KHR)g_real_gipa(inst, "vkGetPhysicalDeviceFormatProperties2KHR");
        store_inst(&d);
    }
    g_bcn_gipa_depth--;
    return res;
}

static VKAPI_ATTR void VKAPI_CALL bcn_DestroyInstance(VkInstance inst, const VkAllocationCallbacks* alloc) {
    InstanceData d;
    if (get_inst(inst, &d)) {
        remove_inst(inst);
        if (d.destroy_instance) d.destroy_instance(inst, alloc);
    }
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL bcn_GetInstanceProcAddr(VkInstance inst, const char* pName) {
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetInstanceProcAddr") == 0) return (PFN_vkVoidFunction)bcn_GetInstanceProcAddr;
    if (strcmp(pName, "vkCreateInstance") == 0) return (PFN_vkVoidFunction)bcn_CreateInstance;
    if (strcmp(pName, "vkDestroyInstance") == 0) return (PFN_vkVoidFunction)bcn_DestroyInstance;
    if (strcmp(pName, "vkEnumerateDeviceExtensionProperties") == 0) return (PFN_vkVoidFunction)bcn_EnumerateDeviceExtensionProperties;
    if (strcmp(pName, "vkCreateDevice") == 0) return (PFN_vkVoidFunction)bcn_CreateDevice;
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures") == 0) return (PFN_vkVoidFunction)bcn_GetPhysicalDeviceFeatures;
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures2") == 0 || strcmp(pName, "vkGetPhysicalDeviceFeatures2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_GetPhysicalDeviceFeatures2;
    if (strcmp(pName, "vkGetPhysicalDeviceProperties") == 0) return (PFN_vkVoidFunction)bcn_GetPhysicalDeviceProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceProperties2") == 0 || strcmp(pName, "vkGetPhysicalDeviceProperties2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_GetPhysicalDeviceProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceFormatProperties") == 0) return (PFN_vkVoidFunction)bcn_GetPhysicalDeviceFormatProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceFormatProperties2") == 0 || strcmp(pName, "vkGetPhysicalDeviceFormatProperties2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_GetPhysicalDeviceFormatProperties2;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)bcn_GetDeviceProcAddr;
    if (strcmp(pName, "vkDestroyDevice") == 0) return (PFN_vkVoidFunction)bcn_DestroyDevice;
    if (strcmp(pName, "vkDeviceWaitIdle") == 0) return (PFN_vkVoidFunction)bcn_DeviceWaitIdle;
    if (strcmp(pName, "vkCreateSwapchainKHR") == 0) return (PFN_vkVoidFunction)bcn_CreateSwapchainKHR;
    if (strcmp(pName, "vkAllocateCommandBuffers") == 0) return (PFN_vkVoidFunction)bcn_AllocateCommandBuffers;
    if (strcmp(pName, "vkFreeCommandBuffers") == 0) return (PFN_vkVoidFunction)bcn_FreeCommandBuffers;
    if (strcmp(pName, "vkCreateBuffer") == 0) return (PFN_vkVoidFunction)bcn_CreateBuffer;
    if (strcmp(pName, "vkCreateImage") == 0) return (PFN_vkVoidFunction)bcn_CreateImage;
    if (strcmp(pName, "vkDestroyImage") == 0) return (PFN_vkVoidFunction)bcn_DestroyImage;
    if (strcmp(pName, "vkCreateImageView") == 0) return (PFN_vkVoidFunction)bcn_CreateImageView;
    if (strcmp(pName, "vkCmdCopyBufferToImage") == 0) return (PFN_vkVoidFunction)bcn_CmdCopyBufferToImage;
    if (strcmp(pName, "vkCmdCopyBufferToImage2") == 0 || strcmp(pName, "vkCmdCopyBufferToImage2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_CmdCopyBufferToImage2;
    if (strcmp(pName, "vkCmdCopyImage") == 0) return (PFN_vkVoidFunction)bcn_CmdCopyImage;
    if (strcmp(pName, "vkCmdCopyImage2") == 0 || strcmp(pName, "vkCmdCopyImage2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_CmdCopyImage2;
    if (strcmp(pName, "vkCmdBlitImage") == 0) return (PFN_vkVoidFunction)bcn_CmdBlitImage;
    if (strcmp(pName, "vkCmdBlitImage2") == 0 || strcmp(pName, "vkCmdBlitImage2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_CmdBlitImage2;
    if (strcmp(pName, "vkCmdCopyImageToBuffer2") == 0 || strcmp(pName, "vkCmdCopyImageToBuffer2KHR") == 0)
        return (PFN_vkVoidFunction)bcn_CmdCopyImageToBuffer2;
    if (strcmp(pName, "vkCmdDrawMultiEXT") == 0) return (PFN_vkVoidFunction)bcn_CmdDrawMultiEXT;
    if (strcmp(pName, "vkCmdDrawMultiIndexedEXT") == 0) return (PFN_vkVoidFunction)bcn_CmdDrawMultiIndexedEXT;
    g_bcn_gipa_depth++;
    PFN_vkVoidFunction fn = g_real_gipa ? g_real_gipa(inst, pName) : NULL;
    g_bcn_gipa_depth--;
    return fn;
}

extern const char *pan_kmod_kbase_atom_layout_name(void) __attribute__((weak));

static bool g_env_loaded = false;
static bool g_session_logged = false;

static void parsnip_trim(char *s) {
    char *p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    if (len >= 2 && ((s[0] == '"' && s[len - 1] == '"') || (s[0] == '\'' && s[len - 1] == '\''))) {
        s[len - 1] = '\0';
        memmove(s, s + 1, len - 1);
    }
}

static char g_parsnip_unknown_keys[512] = {0};
static char g_parsnip_auto_profile[256] = "none";
static char g_crash_report_path[256] = "/sdcard/Download/parsnip_crash_report.txt";
static char g_crash_proc_name[128] = "unknown";
static struct sigaction g_prev_sigact[64];
static bool g_crash_handler_installed = false;

static void parsnip_crash_write_str(int fd, const char *s) {
    if (fd < 0 || !s) return;
    size_t n = 0;
    while (s[n]) n++;
    if (n > 0) (void)write(fd, s, n);
}

static void parsnip_crash_write_num(int fd, int v) {
    char buf[16];
    int i = 0;
    if (v < 0) { parsnip_crash_write_str(fd, "-"); v = -v; }
    if (v == 0) { parsnip_crash_write_str(fd, "0"); return; }
    while (v > 0 && i < 15) { buf[i++] = (char)('0' + (v % 10)); v /= 10; }
    while (i > 0) { char c = buf[--i]; (void)write(fd, &c, 1); }
}

static void parsnip_crash_write_hex(int fd, uint64_t v) {
    static const char hex[] = "0123456789abcdef";
    char buf[20];
    buf[0] = '0'; buf[1] = 'x';
    for (int i = 0; i < 16; ++i)
        buf[2 + i] = hex[(v >> (60 - i * 4)) & 0xf];
    (void)write(fd, buf, 18);
}

static uint64_t parsnip_parse_hex_line(const char *s, int *adv) {
    uint64_t v = 0;
    int i = 0;
    while (s[i]) {
        char c = s[i];
        uint64_t d;
        if (c >= '0' && c <= '9') d = (uint64_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint64_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint64_t)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
        i++;
    }
    if (adv) *adv = i;
    return v;
}

static void parsnip_crash_write_pc_module(int fd, uint64_t pc) {
    int mfd = open("/proc/self/maps", O_RDONLY);
    if (mfd < 0) return;
    char buf[2048];
    char line[320];
    int lpos = 0;
    bool found = false;
    for (;;) {
        ssize_t n = read(mfd, buf, sizeof(buf));
        if (n <= 0) break;
        for (ssize_t i = 0; i < n && !found; ++i) {
            char c = buf[i];
            if (c == '\n' || lpos >= (int)sizeof(line) - 1) {
                line[lpos] = '\0';
                int a1 = 0, a2 = 0, a3 = 0;
                uint64_t start = parsnip_parse_hex_line(line, &a1);
                if (a1 > 0 && line[a1] == '-') {
                    uint64_t end = parsnip_parse_hex_line(line + a1 + 1, &a2);
                    if (pc >= start && pc < end) {
                        /* Parse file offset after perms field */
                        int p = a1 + 1 + a2;
                        while (line[p] == ' ') p++;
                        while (line[p] && line[p] != ' ') p++; /* skip perms */
                        while (line[p] == ' ') p++;
                        uint64_t file_off = parsnip_parse_hex_line(line + p, &a3);
                        /* Find path starting at '/' */
                        const char *path = NULL;
                        for (int k = p + a3; line[k]; ++k) {
                            if (line[k] == '/') { path = line + k; break; }
                        }
                        parsnip_crash_write_str(fd, "\nModule: ");
                        parsnip_crash_write_str(fd, path ? path : "<anon>");
                        parsnip_crash_write_str(fd, " +");
                        parsnip_crash_write_hex(fd, (pc - start) + file_off);
                        found = true;
                    }
                }
                lpos = 0;
            } else {
                line[lpos++] = c;
            }
        }
        if (found) break;
    }
    close(mfd);
}

static void parsnip_signal_handler(int sig, siginfo_t *info, void *uctx) {
    int fd = open(g_crash_report_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        uint64_t fault_addr = info ? (uint64_t)(uintptr_t)info->si_addr : 0;
        uint64_t pc = 0, lr = 0;
#if defined(__aarch64__)
        if (uctx) {
            const ucontext_t *uc = (const ucontext_t *)uctx;
            pc = (uint64_t)uc->uc_mcontext.pc;
            lr = (uint64_t)uc->uc_mcontext.regs[30];
        }
#endif
        parsnip_crash_write_str(fd, "\n=== Parsnip v0.1.0-alpha.4 Fatal Signal Marker ===\nCopyright (c) 2027 Ammar Ashraf\nSignal: ");
        parsnip_crash_write_num(fd, sig);
        parsnip_crash_write_str(fd, "\nFaultAddr: ");
        parsnip_crash_write_hex(fd, fault_addr);
        parsnip_crash_write_str(fd, "\nPC: ");
        parsnip_crash_write_hex(fd, pc);
        parsnip_crash_write_str(fd, "\nLR: ");
        parsnip_crash_write_hex(fd, lr);
        if (pc) parsnip_crash_write_pc_module(fd, pc);
        parsnip_crash_write_str(fd, "\nStage: ");
        parsnip_crash_write_str(fd, (const char *)g_crash_stage);
        parsnip_crash_write_str(fd, "\nProcess: ");
        parsnip_crash_write_str(fd, g_crash_proc_name);
        parsnip_crash_write_str(fd, "\nGPU: ");
        parsnip_crash_write_str(fd, g_crash_gpu_info);
        parsnip_crash_write_str(fd, "\n");
        close(fd);
    }
    if (sig > 0 && sig < 64) {
        struct sigaction *prev = &g_prev_sigact[sig];
        sigaction(sig, prev, NULL);
        if ((prev->sa_flags & SA_SIGINFO) && prev->sa_sigaction) {
            prev->sa_sigaction(sig, info, uctx);
            return;
        } else if (prev->sa_handler != SIG_DFL && prev->sa_handler != SIG_IGN && prev->sa_handler != NULL) {
            prev->sa_handler(sig);
            return;
        }
    }
    raise(sig);
}

static void parsnip_install_crash_handler(const char *cmdline) {
    if (g_crash_handler_installed) return;
    g_crash_handler_installed = true;
    const char *cr = getenv("PARSNIP_CRASH_REPORT");
    if (cr && strcmp(cr, "0") == 0) return;

    if (cmdline && cmdline[0]) {
        strncpy(g_crash_proc_name, cmdline, sizeof(g_crash_proc_name) - 1);
        g_crash_proc_name[sizeof(g_crash_proc_name) - 1] = '\0';
    }
    const char *custom = getenv("PARSNIP_CRASH_REPORT_FILE");
    if (custom && custom[0]) {
        strncpy(g_crash_report_path, custom, sizeof(g_crash_report_path) - 1);
        g_crash_report_path[sizeof(g_crash_report_path) - 1] = '\0';
    } else if (access("/sdcard/Download", W_OK) == 0) {
        strncpy(g_crash_report_path, "/sdcard/Download/parsnip_crash_report.txt", sizeof(g_crash_report_path) - 1);
    } else {
        char app_dir[192] = {0};
        if (cmdline && cmdline[0] && strchr(cmdline, '.') && !strchr(cmdline, '/'))
            snprintf(app_dir, sizeof(app_dir), "/sdcard/Android/data/%s/files", cmdline);
        const char *tmp = getenv("TMPDIR");
        if (app_dir[0] && access(app_dir, W_OK) == 0)
            snprintf(g_crash_report_path, sizeof(g_crash_report_path), "%s/parsnip_crash_report.txt", app_dir);
        else if (tmp && tmp[0])
            snprintf(g_crash_report_path, sizeof(g_crash_report_path), "%s/parsnip_crash_report.txt", tmp);
        else
            strncpy(g_crash_report_path, "/data/local/tmp/parsnip_crash_report.txt", sizeof(g_crash_report_path) - 1);
    }

    static const int sigs[] = { SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL };
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = parsnip_signal_handler;
    sa.sa_flags = SA_SIGINFO | SA_RESETHAND;
    for (size_t i = 0; i < sizeof(sigs) / sizeof(sigs[0]); ++i) {
        int s = sigs[i];
        if (s > 0 && s < 64)
            sigaction(s, &sa, &g_prev_sigact[s]);
    }
}

static uint64_t parsnip_get_total_ram_mb(void) {
    const char *mock_ram = getenv("PARSNIP_MOCK_RAM_MB");
    if (mock_ram && mock_ram[0]) {
        long v = strtol(mock_ram, NULL, 10);
        if (v > 0) return (uint64_t)v;
    }
    FILE *mi = fopen("/proc/meminfo", "r");
    if (!mi) return 8192;
    char line[128];
    uint64_t kb = 0;
    while (fgets(line, sizeof(line), mi)) {
        if (strncmp(line, "MemTotal:", 9) == 0) {
            sscanf(line + 9, "%llu", (unsigned long long *)&kb);
            break;
        }
    }
    fclose(mi);
    return kb ? (kb / 1024ULL) : 8192;
}

static void parsnip_append_auto_tag(const char *tag) {
    if (strcmp(g_parsnip_auto_profile, "none") == 0) {
        strncpy(g_parsnip_auto_profile, tag, sizeof(g_parsnip_auto_profile) - 1);
        g_parsnip_auto_profile[sizeof(g_parsnip_auto_profile) - 1] = '\0';
    } else {
        size_t cur = strlen(g_parsnip_auto_profile);
        if (cur + strlen(tag) + 4 < sizeof(g_parsnip_auto_profile))
            snprintf(g_parsnip_auto_profile + cur, sizeof(g_parsnip_auto_profile) - cur, "+%s", tag);
    }
}

static void parsnip_apply_auto_profiles(const char *cmdline) {
    const char *ap = getenv("PARSNIP_AUTO_PROFILE");
    if (ap && strcmp(ap, "0") == 0) {
        strncpy(g_parsnip_auto_profile, "disabled", sizeof(g_parsnip_auto_profile) - 1);
        return;
    }

    const char *mock_cmd = getenv("PARSNIP_MOCK_CMDLINE");
    const char *proc = (mock_cmd && mock_cmd[0]) ? mock_cmd : (cmdline ? cmdline : "");
    char lower[256] = {0};
    for (size_t i = 0; proc[i] && i < sizeof(lower) - 1; ++i)
        lower[i] = (char)tolower((unsigned char)proc[i]);

    uint64_t ram_mb = parsnip_get_total_ram_mb();
    bool low_ram = (ram_mb <= 6144ULL);

    if (low_ram) {
        setenv("PANVK_BC_MODE", "lowmem", 0);
        parsnip_append_auto_tag("low_ram(<=6G)");
    }

    if (strstr(lower, "eden") || strstr(lower, "citron") || strstr(lower, "sudachi") ||
        strstr(lower, "yuzu") || strstr(lower, "ryujinx") || strstr(lower, "skyline")) {
        setenv("PARSNIP_FP16_CLAMP", "1", 0);
        setenv("PARSNIP_MSAA2X_FALLBACK", "4x", 0);
        parsnip_append_auto_tag("switch_emu");
    } else if (strstr(lower, "dolphin") || strstr(lower, "armsx2") ||
               strstr(lower, "aethersx2") || strstr(lower, "nethersx2")) {
        setenv("PARSNIP_MSAA2X_FALLBACK", "4x", 0);
        parsnip_append_auto_tag("gc_wii_ps2");
    } else if (strstr(lower, "winlator") || strstr(lower, "gamehub") ||
               strstr(lower, "mobox") || strstr(lower, "horizon") ||
               strstr(lower, "micewine") || strstr(lower, "exagear") ||
               strstr(lower, ".exe")) {
        setenv("PARSNIP_HEAP_PERCENT", low_ram ? "0.60" : "0.75", 0);
        setenv("MESA_SHADER_CACHE_DISABLE", "false", 0);
        parsnip_append_auto_tag(low_ram ? "pc_dxvk_lowram" : "pc_dxvk");
    }
}

static void parsnip_apply_profile(const char *prof, int overwrite) {
    if (!prof || !prof[0]) return;
    if (strcasecmp(prof, "lowmem") == 0) {
        setenv("PANVK_BC_MODE", "lowmem", overwrite);
        setenv("PARSNIP_HEAP_PERCENT", "0.50", overwrite);
    } else if (strcasecmp(prof, "compat") == 0) {
        setenv("PANVK_BC_MODE", "exact", overwrite);
        setenv("PARSNIP_FP16_CLAMP", "1", overwrite);
        setenv("PARSNIP_MSAA2X_FALLBACK", "4x", overwrite);
        setenv("PARSNIP_WATCHDOG_MS", "12000", overwrite);
    } else if (strcasecmp(prof, "performance") == 0) {
        setenv("PANVK_BC_MODE", "exact", overwrite);
        setenv("PARSNIP_WATCHDOG_MS", "8000", overwrite);
    } else if (strcasecmp(prof, "balanced") == 0) {
        setenv("PANVK_BC_MODE", "exact", overwrite);
    } else {
        size_t cur = strlen(g_parsnip_unknown_keys);
        if (cur + 64 < sizeof(g_parsnip_unknown_keys))
            snprintf(g_parsnip_unknown_keys + cur, sizeof(g_parsnip_unknown_keys) - cur,
                     "%sprofile=%s(invalid)", cur ? ", " : "", prof);
    }
}

static void parsnip_load_env_file(void) {
    if (g_env_loaded) return;
    g_env_loaded = true;

    char cmdline[256] = {0};
    FILE *cf = fopen("/proc/self/cmdline", "r");
    if (cf) {
        size_t n = fread(cmdline, 1, sizeof(cmdline) - 1, cf);
        cmdline[n] = '\0';
        fclose(cf);
    }

    char app_ext_env[256] = {0};
    char app_cache_env[256] = {0};
    if (cmdline[0] && strchr(cmdline, '.') && !strchr(cmdline, '/')) {
        snprintf(app_ext_env, sizeof(app_ext_env), "/sdcard/Android/data/%s/files/parsnip_env.txt", cmdline);
        snprintf(app_cache_env, sizeof(app_cache_env), "/data/user/0/%s/cache/parsnip_env.txt", cmdline);
    }

    char tmp_path[256] = {0};
    const char *tmpdir = getenv("TMPDIR");
    if (tmpdir && tmpdir[0])
        snprintf(tmp_path, sizeof(tmp_path), "%s/parsnip_env.txt", tmpdir);

    const char *paths[6] = {
        app_ext_env[0] ? app_ext_env : NULL,
        app_cache_env[0] ? app_cache_env : NULL,
        tmp_path[0] ? tmp_path : NULL,
        "/sdcard/Download/parsnip_env.txt",
        "./parsnip_env.txt",
        "/data/local/tmp/parsnip_env.txt",
    };
    const char *custom = getenv("PARSNIP_ENV_FILE");
    FILE *f = (custom && custom[0]) ? fopen(custom, "r") : NULL;
    for (int i = 0; !f && i < 6; ++i)
        if (paths[i]) f = fopen(paths[i], "r");
    if (!f) {
        const char *env_prof = getenv("PARSNIP_PROFILE");
        if (env_prof && env_prof[0])
            parsnip_apply_profile(env_prof, 0);
        parsnip_apply_auto_profiles(cmdline);
        parsnip_install_crash_handler(cmdline);
        return;
    }

    bool in_matching_section = true;
    bool is_section_override = false;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        parsnip_trim(line);
        if (!line[0] || line[0] == '#') continue;
        size_t llen = strlen(line);
        if (line[0] == '[' && line[llen - 1] == ']') {
            line[llen - 1] = '\0';
            char *sec = line + 1;
            parsnip_trim(sec);
            in_matching_section = (sec[0] == '*' || (cmdline[0] && strstr(cmdline, sec) != NULL));
            is_section_override = in_matching_section;
            continue;
        }
        if (!in_matching_section) continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = line;
        char *v = eq + 1;
        parsnip_trim(k);
        parsnip_trim(v);
        if (!k[0]) continue;

        const char *target = NULL;
        if (strcasecmp(k, "profile") == 0) {
            setenv("PARSNIP_PROFILE", v, is_section_override ? 1 : 0);
            parsnip_apply_profile(v, is_section_override ? 1 : 0);
            continue;
        }
        if (strcasecmp(k, "heap_memory_percent") == 0) target = "PARSNIP_HEAP_PERCENT";
        else if (strcasecmp(k, "spoof") == 0) target = "PARSNIP_SPOOF";
        else if (strcasecmp(k, "bcn") == 0) target = "PANVK_BCN";
        else if (strcasecmp(k, "sync") == 0) target = "PARSNIP_SYNC_SUBMIT";
        else if (strcasecmp(k, "noafbc") == 0) target = "PANVK_NOAFBC";
        else if (strcasecmp(k, "log") == 0) target = "PARSNIP_LOG";
        else if (strcasecmp(k, "atom_layout") == 0) target = "PARSNIP_ATOM_LAYOUT";
        else if (strcasecmp(k, "bc_force_emu") == 0) target = "PARSNIP_BC_FORCE_EMU";
        else if (strcasecmp(k, "bc_mip_priority") == 0) target = "PARSNIP_BC_MIP_PRIORITY";
        else if (strcasecmp(k, "tiler_ir") == 0) target = "PANVK_KBASE_TILER_IR";
        else if (strcasecmp(k, "no_crc") == 0) target = "PANVK_NO_CRC";
        else if (strcasecmp(k, "bc_mode") == 0) target = "PANVK_BC_MODE";
        else if (strcasecmp(k, "hud_stats") == 0) target = "PARSNIP_HUD_STATS";
        else if (strcasecmp(k, "fp16_clamp") == 0) target = "PARSNIP_FP16_CLAMP";
        else if (strcasecmp(k, "msaa2x_fallback") == 0) target = "PARSNIP_MSAA2X_FALLBACK";
        else if (strcasecmp(k, "force_linear") == 0) target = "PARSNIP_FORCE_LINEAR";
        else if (strcasecmp(k, "force_sync") == 0) target = "PARSNIP_FORCE_SYNC";
        else if (strcasecmp(k, "bc_staging_cache") == 0) target = "PARSNIP_BC_STAGING_CACHE";
        else if (strcasecmp(k, "watchdog_ms") == 0) target = "PARSNIP_WATCHDOG_MS";
        else if (strcasecmp(k, "auto_profile") == 0) target = "PARSNIP_AUTO_PROFILE";
        else if (strcasecmp(k, "crash_report") == 0) target = "PARSNIP_CRASH_REPORT";
        else if (strcasecmp(k, "bo_pool") == 0) target = "PARSNIP_BO_POOL";
        else if (strcasecmp(k, "compiler_threads") == 0) target = "PARSNIP_COMPILER_THREADS";
        else if (strcasecmp(k, "present_mode") == 0) target = "PARSNIP_PRESENT_MODE";
        else if (strncmp(k, "PARSNIP_", 8) == 0 || strncmp(k, "PANVK_", 6) == 0 || strncmp(k, "PAN_", 4) == 0) {
            target = k;
        } else {
            size_t cur = strlen(g_parsnip_unknown_keys);
            if (cur + strlen(k) + 8 < sizeof(g_parsnip_unknown_keys))
                snprintf(g_parsnip_unknown_keys + cur, sizeof(g_parsnip_unknown_keys) - cur,
                         "%s%s", cur ? ", " : "", k);
            continue;
        }

        setenv(target, v, is_section_override ? 1 : 0);
    }
    fclose(f);
    const char *env_prof = getenv("PARSNIP_PROFILE");
    if (env_prof && env_prof[0])
        parsnip_apply_profile(env_prof, 0);
    parsnip_apply_auto_profiles(cmdline);
    parsnip_install_crash_handler(cmdline);
}

static void parsnip_log_session(VkPhysicalDevice phys, const InstanceData *inst) {
    const char *log_env = getenv("PARSNIP_LOG");
    if (!log_env || strcmp(log_env, "1") != 0) return;
    pthread_mutex_lock(&g_mutex);
    if (g_session_logged) { pthread_mutex_unlock(&g_mutex); return; }
    g_session_logged = true;
    pthread_mutex_unlock(&g_mutex);

    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof(props));
    if (inst->get_phys_props) inst->get_phys_props(phys, &props);
    apply_parsnip_spoof(&props);
    snprintf(g_crash_gpu_info, sizeof(g_crash_gpu_info), "%s (0x%04x:0x%04x API %u.%u.%u)",
             props.deviceName, props.vendorID, props.deviceID,
             VK_API_VERSION_MAJOR(props.apiVersion),
             VK_API_VERSION_MINOR(props.apiVersion),
             VK_API_VERSION_PATCH(props.apiVersion));

    const char *custom_log = getenv("PARSNIP_LOG_FILE");
    char fallback_log[256] = {0};
    const char *log_path = (custom_log && custom_log[0]) ? custom_log : "/sdcard/Download/parsnip_log.txt";
    FILE *f = fopen(log_path, "a");
    if (!f && (!custom_log || !custom_log[0])) {
        if (g_crash_proc_name[0] && strchr(g_crash_proc_name, '.') && !strchr(g_crash_proc_name, '/')) {
            snprintf(fallback_log, sizeof(fallback_log), "/sdcard/Android/data/%s/files/parsnip_log.txt", g_crash_proc_name);
            log_path = fallback_log;
            f = fopen(log_path, "a");
        }
    }
    if (!f && (!custom_log || !custom_log[0])) {
        const char *tmp = getenv("TMPDIR");
        if (tmp && tmp[0]) {
            snprintf(fallback_log, sizeof(fallback_log), "%s/parsnip_log.txt", tmp);
            log_path = fallback_log;
            f = fopen(log_path, "a");
        }
    }
    if (!f && (!custom_log || !custom_log[0])) {
        log_path = "/data/local/tmp/parsnip_log.txt";
        f = fopen(log_path, "a");
    }
    if (!f) return;
    if (ftell(f) >= 4L * 1024L * 1024L) {
        fclose(f);
        f = fopen(log_path, "w");
        if (!f) return;
    }

    time_t now = time(NULL);
    const char *layout = pan_kmod_kbase_atom_layout_name ? pan_kmod_kbase_atom_layout_name() : "mtk72";
    fprintf(f,
            "=== Parsnip v0.1.0-alpha.4 Session (ts=%ld) | Copyright (c) 2027 Ammar Ashraf ===\n"
            "  GPU:         %s (vendor=0x%04x device=0x%04x API=%u.%u.%u)\n"
            "  AtomLayout:  %s\n"
            "  Profile:     %s\n"
            "  AutoProfile: %s\n"
            "  Env:         BCN=%s BC_MODE=%s SPOOF=%s SYNC=%s NOAFBC=%s HEAP_PCT=%s PRESENT=%s BO_POOL=%s\n",
            (long)now,
            props.deviceName, props.vendorID, props.deviceID,
            VK_API_VERSION_MAJOR(props.apiVersion),
            VK_API_VERSION_MINOR(props.apiVersion),
            VK_API_VERSION_PATCH(props.apiVersion),
            layout,
            getenv("PARSNIP_PROFILE") ? getenv("PARSNIP_PROFILE") : "balanced(default)",
            g_parsnip_auto_profile,
            getenv("PANVK_BCN") ? getenv("PANVK_BCN") : "1(default)",
            getenv("PANVK_BC_MODE") ? getenv("PANVK_BC_MODE") : "exact",
            getenv("PARSNIP_SPOOF") ? getenv("PARSNIP_SPOOF") : "none",
            getenv("PARSNIP_SYNC_SUBMIT") ? getenv("PARSNIP_SYNC_SUBMIT") : "0(async)",
            getenv("PANVK_NOAFBC") ? getenv("PANVK_NOAFBC") : "0",
            getenv("PARSNIP_HEAP_PERCENT") ? getenv("PARSNIP_HEAP_PERCENT") : "auto-tier",
            getenv("PARSNIP_PRESENT_MODE") ? getenv("PARSNIP_PRESENT_MODE") : "auto",
            getenv("PARSNIP_BO_POOL") ? getenv("PARSNIP_BO_POOL") : "1(default)");
    if (g_parsnip_unknown_keys[0])
        fprintf(f, "  WARNING:     Unrecognized parsnip_env.txt keys ignored: %s\n", g_parsnip_unknown_keys);
    fclose(f);
}

static void parsnip_log_session(VkPhysicalDevice phys, const InstanceData *inst);

HIDDEN void
panvk_bcn_wrap_hal_device(hwvulkan_device_t *hal_dev)
{
    parsnip_load_env_file();

    const char *env = getenv("PANVK_BCN");
    if (env && strcmp(env, "0") == 0)
        return;

    /* Already wrapped via dual-mode vk_icdGetInstanceProcAddr in vk_android_hal_open */
    if (hal_dev->CreateInstance == bcn_CreateInstance ||
        hal_dev->GetInstanceProcAddr == bcn_GetInstanceProcAddr)
        return;

    g_real_gipa = hal_dev->GetInstanceProcAddr;
    g_real_create_instance = hal_dev->CreateInstance;
    hal_dev->CreateInstance = bcn_CreateInstance;
    hal_dev->GetInstanceProcAddr = bcn_GetInstanceProcAddr;
}

HIDDEN PFN_vkVoidFunction
panvk_bcn_icd_get_instance_proc_addr(VkInstance instance, const char *pName,
                                     PFN_vkGetInstanceProcAddr real_gipa)
{
    if (g_bcn_gipa_depth > 0)
        return real_gipa ? real_gipa(instance, pName) : NULL;

    parsnip_load_env_file();

    const char *env = getenv("PANVK_BCN");
    if (env && strcmp(env, "0") == 0)
        return real_gipa ? real_gipa(instance, pName) : NULL;

    if (real_gipa) {
        g_real_gipa = real_gipa;
        if (!g_real_create_instance)
            g_real_create_instance = (PFN_vkCreateInstance)real_gipa(VK_NULL_HANDLE, "vkCreateInstance");
    }

    if (pName && strcmp(pName, "vkCreateInstance") == 0)
        return (PFN_vkVoidFunction)bcn_CreateInstance;

    g_bcn_gipa_depth++;
    PFN_vkVoidFunction fn = bcn_GetInstanceProcAddr(instance, pName);
    g_bcn_gipa_depth--;
    return fn;
}
