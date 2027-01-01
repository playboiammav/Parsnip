/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026-2027 Ammar Ashraf
 */
#define _GNU_SOURCE
#include <android/log.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>

#include "bcn_shaders/bc1_decode_spv.h"
#include "bcn_shaders/bc2_decode_spv.h"
#include "bcn_shaders/bc3_decode_spv.h"
#include "bcn_shaders/bc4_decode_spv.h"
#include "bcn_shaders/bc5_decode_spv.h"
#include "bcn_shaders/bc6h_decode_spv.h"
#include "bcn_shaders/bc7_decode_spv.h"

#define LAYER_NAME "VK_LAYER_MALI_compat"
#define LAYER_DESC "Mali G57 Vulkan Compatibility Layer (VK_EXT_multi_draw + GPU BC1-BC7 decode)"
#define LOG_TAG "MaliCompatLayer"

/* Immutable ELF-spec-compliant .note.parsnip provenance preserved across llvm-strip */
static const struct {
    uint32_t n_namesz;
    uint32_t n_descsz;
    uint32_t n_type;
    char name[8];
    char desc[160];
} g_parsnip_layer_provenance __attribute__((section(".note.parsnip"), used, aligned(4))) = {
    8, 160, 0x50415253U, "PARSNIP",
    "Parsnip MaliCompat Vulkan Layer | v14.1-r17 | Copyright (c) 2026-2027 Ammar Ashraf | License: MIT | Official: https://github.com/playboiammav/Parsnip"
};
#define LOG_FILE_PATH "/data/local/tmp/mali_layer.log"

#define MAX_INSTANCES 64
#define MAX_DEVICES 64
#define MAX_BCN_IMAGES 2048
#define MAX_CACHED_VIEWS 64

#define LAYER_EXPORT __attribute__((visibility("default")))

typedef enum {
    BCN_FAMILY_NONE = -1,
    BCN_FAMILY_BC1 = 0,
    BCN_FAMILY_BC2 = 1,
    BCN_FAMILY_BC3 = 2,
    BCN_FAMILY_BC4 = 3,
    BCN_FAMILY_BC5 = 4,
    BCN_FAMILY_BC6H = 5,
    BCN_FAMILY_BC7 = 6,
    BCN_FAMILY_COUNT = 7
} BCnFamily;

typedef struct {
    BCnFamily family;
    VkFormat backing_format;
    VkFormat storage_format;
    uint32_t block_bytes;
    uint32_t mode_flags;
    bool needs_mutable;
} BCnFormatInfo;

static bool get_bcn_format_info(VkFormat fmt, BCnFormatInfo* out) {
    memset(out, 0, sizeof(*out));
    out->family = BCN_FAMILY_NONE;
    switch (fmt) {
    case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC1;
        out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 8;
        out->mode_flags = 0;
        return true;
    case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC1;
        out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 8;
        out->mode_flags = 0;
        out->needs_mutable = true;
        return true;
    case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC1;
        out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 8;
        out->mode_flags = 1;
        return true;
    case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC1;
        out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 8;
        out->mode_flags = 1;
        out->needs_mutable = true;
        return true;
    case VK_FORMAT_BC2_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC2;
        out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 16;
        return true;
    case VK_FORMAT_BC2_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC2;
        out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 16;
        out->needs_mutable = true;
        return true;
    case VK_FORMAT_BC3_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC3;
        out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 16;
        return true;
    case VK_FORMAT_BC3_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC3;
        out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 16;
        out->needs_mutable = true;
        return true;
    case VK_FORMAT_BC4_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC4;
        out->backing_format = VK_FORMAT_R8_UNORM;
        out->storage_format = VK_FORMAT_R8_UINT;
        out->block_bytes = 8;
        out->mode_flags = 0;
        out->needs_mutable = true;
        return true;
    case VK_FORMAT_BC4_SNORM_BLOCK:
        out->family = BCN_FAMILY_BC4;
        out->backing_format = VK_FORMAT_R8_SNORM;
        out->storage_format = VK_FORMAT_R8_UINT;
        out->block_bytes = 8;
        out->mode_flags = 1;
        out->needs_mutable = true;
        return true;
    case VK_FORMAT_BC5_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC5;
        out->backing_format = VK_FORMAT_R8G8_UNORM;
        out->storage_format = VK_FORMAT_R8G8_UINT;
        out->block_bytes = 16;
        out->mode_flags = 0;
        out->needs_mutable = true;
        return true;
    case VK_FORMAT_BC5_SNORM_BLOCK:
        out->family = BCN_FAMILY_BC5;
        out->backing_format = VK_FORMAT_R8G8_SNORM;
        out->storage_format = VK_FORMAT_R8G8_UINT;
        out->block_bytes = 16;
        out->mode_flags = 1;
        out->needs_mutable = true;
        return true;
    case VK_FORMAT_BC6H_UFLOAT_BLOCK:
        out->family = BCN_FAMILY_BC6H;
        out->backing_format = VK_FORMAT_R16G16B16A16_SFLOAT;
        out->storage_format = VK_FORMAT_R16G16B16A16_SFLOAT;
        out->block_bytes = 16;
        out->mode_flags = 0;
        return true;
    case VK_FORMAT_BC6H_SFLOAT_BLOCK:
        out->family = BCN_FAMILY_BC6H;
        out->backing_format = VK_FORMAT_R16G16B16A16_SFLOAT;
        out->storage_format = VK_FORMAT_R16G16B16A16_SFLOAT;
        out->block_bytes = 16;
        out->mode_flags = 1;
        return true;
    case VK_FORMAT_BC7_UNORM_BLOCK:
        out->family = BCN_FAMILY_BC7;
        out->backing_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 16;
        return true;
    case VK_FORMAT_BC7_SRGB_BLOCK:
        out->family = BCN_FAMILY_BC7;
        out->backing_format = VK_FORMAT_R8G8B8A8_SRGB;
        out->storage_format = VK_FORMAT_R8G8B8A8_UNORM;
        out->block_bytes = 16;
        out->needs_mutable = true;
        return true;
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
    default: *code = NULL; *size = 0; break;
    }
}

static pthread_mutex_t g_table_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;

static void layer_log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(ANDROID_LOG_INFO, LOG_TAG, fmt, ap);
    va_end(ap);

    pthread_mutex_lock(&g_log_mutex);
    FILE* f = fopen(LOG_FILE_PATH, "a");
    if (f) {
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
        fputc('\n', f);
        fclose(f);
    }
    pthread_mutex_unlock(&g_log_mutex);
}

static inline void* get_dispatch_key(const void* handle) {
    return *(void* const*)handle;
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
    void* key;
    PFN_vkGetInstanceProcAddr next_gipa;
    PFN_vkDestroyInstance destroy_instance;
    PFN_vkEnumerateDeviceExtensionProperties enum_dev_exts;
    PFN_vkEnumerateDeviceLayerProperties enum_dev_layers;
    PFN_vkCreateDevice create_device;
    PFN_vkGetPhysicalDeviceFeatures get_phys_features;
    PFN_vkGetPhysicalDeviceFeatures2 get_phys_features2;
    PFN_vkGetPhysicalDeviceFeatures2KHR get_phys_features2_khr;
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

    /* Shared BCn compute resources + per-family pipelines */
    bool bcn_shared_init;
    bool bcn_shared_ok;
    VkDescriptorSetLayout bcn_dsl;
    VkPipelineLayout bcn_pl;
    VkDescriptorPool bcn_dpool;
    bool fam_init_done[BCN_FAMILY_COUNT];
    VkShaderModule fam_sm[BCN_FAMILY_COUNT];
    VkPipeline fam_pipe[BCN_FAMILY_COUNT];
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
    VkExtent3D extent;
    uint32_t mip_levels;
    uint32_t array_layers;
    uint32_t view_count;
    CachedView views[MAX_CACHED_VIEWS];
} TrackedBCnImage;

static InstanceData g_instances[MAX_INSTANCES];
static DeviceData g_devices[MAX_DEVICES];
static TrackedBCnImage g_bcn_images[MAX_BCN_IMAGES];

static bool get_instance_data(const void* handle, InstanceData* out) {
    if (!handle) return false;
    void* key = get_dispatch_key(handle);
    bool found = false;
    pthread_mutex_lock(&g_table_mutex);
    for (int i = 0; i < MAX_INSTANCES; ++i) {
        if (g_instances[i].key == key) {
            *out = g_instances[i];
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&g_table_mutex);
    return found;
}

static void store_instance_data(const InstanceData* data) {
    pthread_mutex_lock(&g_table_mutex);
    int free_slot = -1;
    for (int i = 0; i < MAX_INSTANCES; ++i) {
        if (g_instances[i].key == data->key) {
            g_instances[i] = *data;
            pthread_mutex_unlock(&g_table_mutex);
            return;
        }
        if (free_slot < 0 && g_instances[i].key == NULL) free_slot = i;
    }
    if (free_slot >= 0) g_instances[free_slot] = *data;
    pthread_mutex_unlock(&g_table_mutex);
}

static void remove_instance_data(const void* handle) {
    if (!handle) return;
    void* key = get_dispatch_key(handle);
    pthread_mutex_lock(&g_table_mutex);
    for (int i = 0; i < MAX_INSTANCES; ++i) {
        if (g_instances[i].key == key) {
            memset(&g_instances[i], 0, sizeof(g_instances[i]));
            break;
        }
    }
    pthread_mutex_unlock(&g_table_mutex);
}

static bool get_device_data(const void* handle, DeviceData* out) {
    if (!handle) return false;
    void* key = get_dispatch_key(handle);
    bool found = false;
    pthread_mutex_lock(&g_table_mutex);
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (g_devices[i].key == key) {
            *out = g_devices[i];
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&g_table_mutex);
    return found;
}

static DeviceData* get_device_slot_locked(void* key) {
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (g_devices[i].key == key) return &g_devices[i];
    }
    return NULL;
}

static void store_device_data(const DeviceData* data) {
    pthread_mutex_lock(&g_table_mutex);
    int free_slot = -1;
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (g_devices[i].key == data->key) {
            g_devices[i] = *data;
            pthread_mutex_unlock(&g_table_mutex);
            return;
        }
        if (free_slot < 0 && g_devices[i].key == NULL) free_slot = i;
    }
    if (free_slot >= 0) g_devices[free_slot] = *data;
    pthread_mutex_unlock(&g_table_mutex);
}

static void track_bcn_image(VkDevice device, VkImage image,
                            const VkImageCreateInfo* ci,
                            const BCnFormatInfo* info) {
    void* dev_key = get_dispatch_key(device);
    pthread_mutex_lock(&g_table_mutex);
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (!g_bcn_images[i].in_use) {
            memset(&g_bcn_images[i], 0, sizeof(g_bcn_images[i]));
            g_bcn_images[i].in_use = true;
            g_bcn_images[i].dev_key = dev_key;
            g_bcn_images[i].device = device;
            g_bcn_images[i].image = image;
            g_bcn_images[i].orig_format = ci->format;
            g_bcn_images[i].fmt_info = *info;
            g_bcn_images[i].extent = ci->extent;
            g_bcn_images[i].mip_levels = ci->mipLevels;
            g_bcn_images[i].array_layers = ci->arrayLayers;
            break;
        }
    }
    pthread_mutex_unlock(&g_table_mutex);
}

static bool is_tracked_bcn_image(void* dev_key, VkImage image, TrackedBCnImage* out) {
    bool found = false;
    pthread_mutex_lock(&g_table_mutex);
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (g_bcn_images[i].in_use &&
            g_bcn_images[i].dev_key == dev_key &&
            g_bcn_images[i].image == image) {
            if (out) *out = g_bcn_images[i];
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&g_table_mutex);
    return found;
}

static VkImageView get_or_create_bcn_storage_view(
    DeviceData* dev, const TrackedBCnImage* img, uint32_t mip, uint32_t layer) {
    pthread_mutex_lock(&g_table_mutex);
    int slot = -1;
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (g_bcn_images[i].in_use &&
            g_bcn_images[i].dev_key == dev->key &&
            g_bcn_images[i].image == img->image) {
            slot = i;
            for (uint32_t v = 0; v < g_bcn_images[i].view_count; ++v) {
                if (g_bcn_images[i].views[v].mip == mip &&
                    g_bcn_images[i].views[v].layer == layer) {
                    VkImageView existing = g_bcn_images[i].views[v].view;
                    pthread_mutex_unlock(&g_table_mutex);
                    return existing;
                }
            }
            break;
        }
    }
    pthread_mutex_unlock(&g_table_mutex);

    if (slot < 0 || !dev->create_image_view) return VK_NULL_HANDLE;

    VkImageViewCreateInfo vci;
    memset(&vci, 0, sizeof(vci));
    vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vci.image = img->image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = img->fmt_info.storage_format;
    vci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vci.subresourceRange.baseMipLevel = mip;
    vci.subresourceRange.levelCount = 1;
    vci.subresourceRange.baseArrayLayer = layer;
    vci.subresourceRange.layerCount = 1;

    VkImageView view = VK_NULL_HANDLE;
    if (dev->create_image_view(dev->device, &vci, NULL, &view) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }

    pthread_mutex_lock(&g_table_mutex);
    if (g_bcn_images[slot].in_use &&
        g_bcn_images[slot].image == img->image &&
        g_bcn_images[slot].view_count < MAX_CACHED_VIEWS) {
        uint32_t idx = g_bcn_images[slot].view_count++;
        g_bcn_images[slot].views[idx].mip = mip;
        g_bcn_images[slot].views[idx].layer = layer;
        g_bcn_images[slot].views[idx].view = view;
    }
    pthread_mutex_unlock(&g_table_mutex);
    return view;
}

static bool ensure_bcn_pipeline(void* dev_key, BCnFamily fam, DeviceData* out_dev) {
    if (fam < 0 || fam >= BCN_FAMILY_COUNT) return false;

    pthread_mutex_lock(&g_table_mutex);
    DeviceData* slot = get_device_slot_locked(dev_key);
    if (!slot) {
        pthread_mutex_unlock(&g_table_mutex);
        return false;
    }
    if (slot->bcn_shared_init && slot->fam_init_done[fam]) {
        *out_dev = *slot;
        bool ok = slot->bcn_shared_ok && (slot->fam_pipe[fam] != VK_NULL_HANDLE);
        pthread_mutex_unlock(&g_table_mutex);
        return ok;
    }
    DeviceData dev = *slot;
    pthread_mutex_unlock(&g_table_mutex);

    /* 1. Initialize shared DSL / PL / DescriptorPool once per device */
    if (!dev.bcn_shared_init) {
        bool shared_ok = false;
        VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
        VkPipelineLayout pl = VK_NULL_HANDLE;
        VkDescriptorPool dpool = VK_NULL_HANDLE;

        if (dev.create_dsl && dev.create_pl && dev.create_dpool) {
            VkDescriptorSetLayoutBinding bindings[2];
            memset(bindings, 0, sizeof(bindings));
            bindings[0].binding = 0;
            bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            bindings[0].descriptorCount = 1;
            bindings[0].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
            bindings[1].binding = 1;
            bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            bindings[1].descriptorCount = 1;
            bindings[1].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

            VkDescriptorSetLayoutCreateInfo dslci;
            memset(&dslci, 0, sizeof(dslci));
            dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            dslci.bindingCount = 2;
            dslci.pBindings = bindings;

            VkPushConstantRange pcr;
            pcr.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
            pcr.offset = 0;
            pcr.size = sizeof(BCnPushConstants);

            VkPipelineLayoutCreateInfo plci;
            memset(&plci, 0, sizeof(plci));
            plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            plci.setLayoutCount = 1;
            plci.pSetLayouts = &dsl;
            plci.pushConstantRangeCount = 1;
            plci.pPushConstantRanges = &pcr;

            VkDescriptorPoolSize psizes[2];
            psizes[0].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            psizes[0].descriptorCount = 4096;
            psizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            psizes[1].descriptorCount = 4096;

            VkDescriptorPoolCreateInfo dpci;
            memset(&dpci, 0, sizeof(dpci));
            dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
            dpci.maxSets = 4096;
            dpci.poolSizeCount = 2;
            dpci.pPoolSizes = psizes;

            if (dev.create_dsl(dev.device, &dslci, NULL, &dsl) == VK_SUCCESS &&
                dev.create_pl(dev.device, &plci, NULL, &pl) == VK_SUCCESS &&
                dev.create_dpool(dev.device, &dpci, NULL, &dpool) == VK_SUCCESS) {
                shared_ok = true;
            }
        }

        pthread_mutex_lock(&g_table_mutex);
        slot = get_device_slot_locked(dev_key);
        if (slot && !slot->bcn_shared_init) {
            slot->bcn_shared_init = true;
            slot->bcn_shared_ok = shared_ok;
            slot->bcn_dsl = dsl;
            slot->bcn_pl = pl;
            slot->bcn_dpool = dpool;
        }
        if (slot) dev = *slot;
        pthread_mutex_unlock(&g_table_mutex);
    }

    if (!dev.bcn_shared_ok) return false;

    /* 2. Initialize specific BCn family compute pipeline lazily */
    if (!dev.fam_init_done[fam]) {
        const uint32_t* spv_code = NULL;
        size_t spv_size = 0;
        get_family_spv(fam, &spv_code, &spv_size);

        VkShaderModule sm = VK_NULL_HANDLE;
        VkPipeline pipe = VK_NULL_HANDLE;
        if (spv_code && spv_size > 0 && dev.create_shader_module && dev.create_compute_pipelines) {
            VkShaderModuleCreateInfo smci;
            memset(&smci, 0, sizeof(smci));
            smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            smci.codeSize = spv_size;
            smci.pCode = spv_code;

            if (dev.create_shader_module(dev.device, &smci, NULL, &sm) == VK_SUCCESS) {
                VkComputePipelineCreateInfo cpci;
                memset(&cpci, 0, sizeof(cpci));
                cpci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
                cpci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                cpci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
                cpci.stage.module = sm;
                cpci.stage.pName = "main";
                cpci.layout = dev.bcn_pl;
                dev.create_compute_pipelines(dev.device, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe);
            }
        }

        pthread_mutex_lock(&g_table_mutex);
        slot = get_device_slot_locked(dev_key);
        if (slot && !slot->fam_init_done[fam]) {
            slot->fam_init_done[fam] = true;
            slot->fam_sm[fam] = sm;
            slot->fam_pipe[fam] = pipe;
        }
        if (slot) *out_dev = *slot;
        pthread_mutex_unlock(&g_table_mutex);

        layer_log("[BCn] Lazy compute pipeline family=%d: %s",
                  (int)fam, (pipe != VK_NULL_HANDLE) ? "SUCCESS" : "FAILED");
        return pipe != VK_NULL_HANDLE;
    }

    *out_dev = dev;
    return dev.fam_pipe[fam] != VK_NULL_HANDLE;
}

static VkLayerInstanceCreateInfo* find_instance_link_info(const VkInstanceCreateInfo* pCreateInfo) {
    VkLayerInstanceCreateInfo* info = (VkLayerInstanceCreateInfo*)pCreateInfo->pNext;
    while (info) {
        if (info->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO &&
            info->function == VK_LAYER_LINK_INFO) {
            return info;
        }
        info = (VkLayerInstanceCreateInfo*)info->pNext;
    }
    return NULL;
}

static VkLayerDeviceCreateInfo* find_device_link_info(const VkDeviceCreateInfo* pCreateInfo) {
    VkLayerDeviceCreateInfo* info = (VkLayerDeviceCreateInfo*)pCreateInfo->pNext;
    while (info) {
        if (info->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO &&
            info->function == VK_LAYER_LINK_INFO) {
            return info;
        }
        info = (VkLayerDeviceCreateInfo*)info->pNext;
    }
    return NULL;
}

static VKAPI_ATTR VkResult VKAPI_CALL mali_CreateInstance(
    const VkInstanceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkInstance* pInstance) {
    VkLayerInstanceCreateInfo* link = find_instance_link_info(pCreateInfo);
    if (!link || !link->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr next_gipa = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;

    PFN_vkCreateInstance next_create =
        (PFN_vkCreateInstance)next_gipa(VK_NULL_HANDLE, "vkCreateInstance");
    if (!next_create) return VK_ERROR_INITIALIZATION_FAILED;

    VkResult res = next_create(pCreateInfo, pAllocator, pInstance);
    if (res == VK_SUCCESS && pInstance && *pInstance) {
        InstanceData data;
        memset(&data, 0, sizeof(data));
        data.key = get_dispatch_key(*pInstance);
        data.next_gipa = next_gipa;
        data.destroy_instance =
            (PFN_vkDestroyInstance)next_gipa(*pInstance, "vkDestroyInstance");
        data.enum_dev_exts =
            (PFN_vkEnumerateDeviceExtensionProperties)next_gipa(*pInstance, "vkEnumerateDeviceExtensionProperties");
        data.enum_dev_layers =
            (PFN_vkEnumerateDeviceLayerProperties)next_gipa(*pInstance, "vkEnumerateDeviceLayerProperties");
        data.create_device =
            (PFN_vkCreateDevice)next_gipa(*pInstance, "vkCreateDevice");
        data.get_phys_features =
            (PFN_vkGetPhysicalDeviceFeatures)next_gipa(*pInstance, "vkGetPhysicalDeviceFeatures");
        data.get_phys_features2 =
            (PFN_vkGetPhysicalDeviceFeatures2)next_gipa(*pInstance, "vkGetPhysicalDeviceFeatures2");
        data.get_phys_features2_khr =
            (PFN_vkGetPhysicalDeviceFeatures2KHR)next_gipa(*pInstance, "vkGetPhysicalDeviceFeatures2KHR");
        data.get_phys_props2 =
            (PFN_vkGetPhysicalDeviceProperties2)next_gipa(*pInstance, "vkGetPhysicalDeviceProperties2");
        data.get_phys_props2_khr =
            (PFN_vkGetPhysicalDeviceProperties2KHR)next_gipa(*pInstance, "vkGetPhysicalDeviceProperties2KHR");
        data.get_phys_fmt_props =
            (PFN_vkGetPhysicalDeviceFormatProperties)next_gipa(*pInstance, "vkGetPhysicalDeviceFormatProperties");
        data.get_phys_fmt_props2 =
            (PFN_vkGetPhysicalDeviceFormatProperties2)next_gipa(*pInstance, "vkGetPhysicalDeviceFormatProperties2");
        data.get_phys_fmt_props2_khr =
            (PFN_vkGetPhysicalDeviceFormatProperties2KHR)next_gipa(*pInstance, "vkGetPhysicalDeviceFormatProperties2KHR");
        store_instance_data(&data);
        layer_log("[vkCreateInstance] Initialized %s (BC1-BC7 + multi_draw)", LAYER_NAME);
    }
    return res;
}

static VKAPI_ATTR void VKAPI_CALL mali_DestroyInstance(
    VkInstance instance,
    const VkAllocationCallbacks* pAllocator) {
    InstanceData inst;
    if (get_instance_data(instance, &inst)) {
        remove_instance_data(instance);
        if (inst.destroy_instance) inst.destroy_instance(instance, pAllocator);
    }
}

LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceLayerProperties(
    uint32_t* pPropertyCount,
    VkLayerProperties* pProperties) {
    if (!pPropertyCount) return VK_ERROR_INITIALIZATION_FAILED;
    if (!pProperties) {
        *pPropertyCount = 1;
        return VK_SUCCESS;
    }
    if (*pPropertyCount == 0) return VK_INCOMPLETE;
    memset(&pProperties[0], 0, sizeof(VkLayerProperties));
    strncpy(pProperties[0].layerName, LAYER_NAME, VK_MAX_EXTENSION_NAME_SIZE - 1);
    strncpy(pProperties[0].description, LAYER_DESC, VK_MAX_DESCRIPTION_SIZE - 1);
    pProperties[0].specVersion = VK_MAKE_API_VERSION(0, 1, 3, 0);
    pProperties[0].implementationVersion = 3;
    *pPropertyCount = 1;
    return VK_SUCCESS;
}

LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceExtensionProperties(
    const char* pLayerName,
    uint32_t* pPropertyCount,
    VkExtensionProperties* pProperties) {
    (void)pProperties;
    if (pLayerName && strcmp(pLayerName, LAYER_NAME) == 0) {
        if (pPropertyCount) *pPropertyCount = 0;
        return VK_SUCCESS;
    }
    return VK_ERROR_LAYER_NOT_PRESENT;
}

LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceLayerProperties(
    VkPhysicalDevice physicalDevice,
    uint32_t* pPropertyCount,
    VkLayerProperties* pProperties) {
    (void)physicalDevice;
    return vkEnumerateInstanceLayerProperties(pPropertyCount, pProperties);
}

LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(
    VkPhysicalDevice physicalDevice,
    const char* pLayerName,
    uint32_t* pPropertyCount,
    VkExtensionProperties* pProperties) {
    if (!pPropertyCount) return VK_ERROR_INITIALIZATION_FAILED;

    if (pLayerName && strcmp(pLayerName, LAYER_NAME) == 0) {
        if (!pProperties) {
            *pPropertyCount = 1;
            return VK_SUCCESS;
        }
        if (*pPropertyCount == 0) return VK_INCOMPLETE;
        memset(&pProperties[0], 0, sizeof(VkExtensionProperties));
        strncpy(pProperties[0].extensionName, VK_EXT_MULTI_DRAW_EXTENSION_NAME,
                VK_MAX_EXTENSION_NAME_SIZE - 1);
        pProperties[0].specVersion = 1;
        *pPropertyCount = 1;
        return VK_SUCCESS;
    }

    InstanceData inst;
    if (!get_instance_data(physicalDevice, &inst) || !inst.enum_dev_exts) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pLayerName != NULL) {
        return inst.enum_dev_exts(physicalDevice, pLayerName, pPropertyCount, pProperties);
    }

    uint32_t drv_count = 0;
    VkResult res = inst.enum_dev_exts(physicalDevice, NULL, &drv_count, NULL);
    if (res != VK_SUCCESS) return res;

    VkExtensionProperties* drv_exts = NULL;
    if (drv_count > 0) {
        drv_exts = (VkExtensionProperties*)malloc(sizeof(VkExtensionProperties) * drv_count);
        if (!drv_exts) return VK_ERROR_OUT_OF_HOST_MEMORY;
        res = inst.enum_dev_exts(physicalDevice, NULL, &drv_count, drv_exts);
        if (res != VK_SUCCESS && res != VK_INCOMPLETE) {
            free(drv_exts);
            return res;
        }
    }

    bool has_multi_draw = false;
    for (uint32_t i = 0; i < drv_count; ++i) {
        if (strcmp(drv_exts[i].extensionName, VK_EXT_MULTI_DRAW_EXTENSION_NAME) == 0) {
            has_multi_draw = true;
            break;
        }
    }

    uint32_t total = drv_count + (has_multi_draw ? 0u : 1u);
    if (!pProperties) {
        *pPropertyCount = total;
        free(drv_exts);
        return VK_SUCCESS;
    }

    uint32_t capacity = *pPropertyCount;
    uint32_t copy_drv = drv_count < capacity ? drv_count : capacity;
    if (copy_drv > 0 && drv_exts) {
        memcpy(pProperties, drv_exts, sizeof(VkExtensionProperties) * copy_drv);
    }

    uint32_t written = copy_drv;
    if (!has_multi_draw && written < capacity) {
        memset(&pProperties[written], 0, sizeof(VkExtensionProperties));
        strncpy(pProperties[written].extensionName, VK_EXT_MULTI_DRAW_EXTENSION_NAME,
                VK_MAX_EXTENSION_NAME_SIZE - 1);
        pProperties[written].specVersion = 1;
        written++;
    }

    *pPropertyCount = written;
    free(drv_exts);
    return (written < total) ? VK_INCOMPLETE : VK_SUCCESS;
}

static void patch_multi_draw_features(VkPhysicalDeviceFeatures2* pFeatures) {
    if (!pFeatures) return;
    pFeatures->features.textureCompressionBC = VK_TRUE;
    VkBaseOutStructure* node = (VkBaseOutStructure*)pFeatures->pNext;
    while (node) {
        if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_FEATURES_EXT) {
            VkPhysicalDeviceMultiDrawFeaturesEXT* md =
                (VkPhysicalDeviceMultiDrawFeaturesEXT*)node;
            md->multiDraw = VK_TRUE;
        }
        node = node->pNext;
    }
}

static void patch_multi_draw_properties(VkPhysicalDeviceProperties2* pProperties) {
    if (!pProperties) return;
    VkBaseOutStructure* node = (VkBaseOutStructure*)pProperties->pNext;
    while (node) {
        if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_PROPERTIES_EXT) {
            VkPhysicalDeviceMultiDrawPropertiesEXT* md =
                (VkPhysicalDeviceMultiDrawPropertiesEXT*)node;
            if (md->maxMultiDrawCount == 0) md->maxMultiDrawCount = 2048;
        }
        node = node->pNext;
    }
}

static void patch_bcn_format_props(VkFormat format, VkFormatProperties* props) {
    BCnFormatInfo info;
    if (!props || !get_bcn_format_info(format, &info)) return;
    props->optimalTilingFeatures |=
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_TRANSFER_DST_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
        VK_FORMAT_FEATURE_BLIT_SRC_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
}

static VKAPI_ATTR void VKAPI_CALL mali_GetPhysicalDeviceFeatures(
    VkPhysicalDevice physicalDevice,
    VkPhysicalDeviceFeatures* pFeatures) {
    InstanceData inst;
    if (get_instance_data(physicalDevice, &inst) && inst.get_phys_features) {
        inst.get_phys_features(physicalDevice, pFeatures);
    }
    if (pFeatures) pFeatures->textureCompressionBC = VK_TRUE;
}

static VKAPI_ATTR void VKAPI_CALL mali_GetPhysicalDeviceFeatures2(
    VkPhysicalDevice physicalDevice,
    VkPhysicalDeviceFeatures2* pFeatures) {
    InstanceData inst;
    if (get_instance_data(physicalDevice, &inst) && inst.get_phys_features2) {
        inst.get_phys_features2(physicalDevice, pFeatures);
    }
    patch_multi_draw_features(pFeatures);
}

static VKAPI_ATTR void VKAPI_CALL mali_GetPhysicalDeviceFeatures2KHR(
    VkPhysicalDevice physicalDevice,
    VkPhysicalDeviceFeatures2* pFeatures) {
    InstanceData inst;
    if (get_instance_data(physicalDevice, &inst)) {
        if (inst.get_phys_features2_khr) inst.get_phys_features2_khr(physicalDevice, pFeatures);
        else if (inst.get_phys_features2) inst.get_phys_features2(physicalDevice, pFeatures);
    }
    patch_multi_draw_features(pFeatures);
}

static VKAPI_ATTR void VKAPI_CALL mali_GetPhysicalDeviceProperties2(
    VkPhysicalDevice physicalDevice,
    VkPhysicalDeviceProperties2* pProperties) {
    InstanceData inst;
    if (get_instance_data(physicalDevice, &inst) && inst.get_phys_props2) {
        inst.get_phys_props2(physicalDevice, pProperties);
    }
    patch_multi_draw_properties(pProperties);
}

static VKAPI_ATTR void VKAPI_CALL mali_GetPhysicalDeviceProperties2KHR(
    VkPhysicalDevice physicalDevice,
    VkPhysicalDeviceProperties2* pProperties) {
    InstanceData inst;
    if (get_instance_data(physicalDevice, &inst)) {
        if (inst.get_phys_props2_khr) inst.get_phys_props2_khr(physicalDevice, pProperties);
        else if (inst.get_phys_props2) inst.get_phys_props2(physicalDevice, pProperties);
    }
    patch_multi_draw_properties(pProperties);
}

static VKAPI_ATTR void VKAPI_CALL mali_GetPhysicalDeviceFormatProperties(
    VkPhysicalDevice physicalDevice,
    VkFormat format,
    VkFormatProperties* pFormatProperties) {
    InstanceData inst;
    if (get_instance_data(physicalDevice, &inst) && inst.get_phys_fmt_props) {
        inst.get_phys_fmt_props(physicalDevice, format, pFormatProperties);
    }
    patch_bcn_format_props(format, pFormatProperties);
}

static VKAPI_ATTR void VKAPI_CALL mali_GetPhysicalDeviceFormatProperties2(
    VkPhysicalDevice physicalDevice,
    VkFormat format,
    VkFormatProperties2* pFormatProperties) {
    InstanceData inst;
    if (get_instance_data(physicalDevice, &inst) && inst.get_phys_fmt_props2) {
        inst.get_phys_fmt_props2(physicalDevice, format, pFormatProperties);
    }
    if (pFormatProperties) patch_bcn_format_props(format, &pFormatProperties->formatProperties);
}

static VKAPI_ATTR void VKAPI_CALL mali_GetPhysicalDeviceFormatProperties2KHR(
    VkPhysicalDevice physicalDevice,
    VkFormat format,
    VkFormatProperties2* pFormatProperties) {
    InstanceData inst;
    if (get_instance_data(physicalDevice, &inst)) {
        if (inst.get_phys_fmt_props2_khr) inst.get_phys_fmt_props2_khr(physicalDevice, format, pFormatProperties);
        else if (inst.get_phys_fmt_props2) inst.get_phys_fmt_props2(physicalDevice, format, pFormatProperties);
    }
    if (pFormatProperties) patch_bcn_format_props(format, &pFormatProperties->formatProperties);
}

static VKAPI_ATTR VkResult VKAPI_CALL mali_CreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkDevice* pDevice) {
    VkLayerDeviceCreateInfo* link = find_device_link_info(pCreateInfo);
    if (!link || !link->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr next_gipa = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr next_gdpa = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;

    PFN_vkCreateDevice next_create =
        (PFN_vkCreateDevice)next_gipa(VK_NULL_HANDLE, "vkCreateDevice");
    if (!next_create) {
        InstanceData inst;
        if (get_instance_data(physicalDevice, &inst)) next_create = inst.create_device;
    }
    if (!next_create) return VK_ERROR_INITIALIZATION_FAILED;

    VkDeviceCreateInfo mod_ci = *pCreateInfo;

    VkPhysicalDeviceFeatures mod_feats;
    bool req_bc_v1 = (pCreateInfo->pEnabledFeatures != NULL) &&
                     (pCreateInfo->pEnabledFeatures->textureCompressionBC == VK_TRUE);
    if (req_bc_v1) {
        mod_feats = *pCreateInfo->pEnabledFeatures;
        mod_feats.textureCompressionBC = VK_FALSE;
        mod_ci.pEnabledFeatures = &mod_feats;
    }

    VkPhysicalDeviceFeatures2* patched_f2[8];
    int patched_f2_count = 0;
    VkBaseOutStructure* pnext = (VkBaseOutStructure*)pCreateInfo->pNext;
    while (pnext) {
        if (pnext->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) {
            VkPhysicalDeviceFeatures2* f2 = (VkPhysicalDeviceFeatures2*)pnext;
            if (f2->features.textureCompressionBC == VK_TRUE && patched_f2_count < 8) {
                f2->features.textureCompressionBC = VK_FALSE;
                patched_f2[patched_f2_count++] = f2;
            }
        }
        pnext = pnext->pNext;
    }

    const char** filtered_exts = NULL;
    uint32_t filtered_count = 0;
    if (pCreateInfo->enabledExtensionCount > 0 && pCreateInfo->ppEnabledExtensionNames) {
        filtered_exts = (const char**)malloc(sizeof(const char*) * pCreateInfo->enabledExtensionCount);
        if (!filtered_exts) {
            for (int i = 0; i < patched_f2_count; ++i) patched_f2[i]->features.textureCompressionBC = VK_TRUE;
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        for (uint32_t i = 0; i < pCreateInfo->enabledExtensionCount; ++i) {
            const char* ext = pCreateInfo->ppEnabledExtensionNames[i];
            if (!ext || strcmp(ext, VK_EXT_MULTI_DRAW_EXTENSION_NAME) == 0) continue;
            filtered_exts[filtered_count++] = ext;
        }
        mod_ci.enabledExtensionCount = filtered_count;
        mod_ci.ppEnabledExtensionNames = filtered_exts;
    }

    VkResult res = next_create(physicalDevice, &mod_ci, pAllocator, pDevice);
    free(filtered_exts);
    for (int i = 0; i < patched_f2_count; ++i) {
        patched_f2[i]->features.textureCompressionBC = VK_TRUE;
    }

    if (res == VK_SUCCESS && pDevice && *pDevice) {
        VkDevice d = *pDevice;
        DeviceData dev;
        memset(&dev, 0, sizeof(dev));
        dev.key = get_dispatch_key(d);
        dev.device = d;
        dev.next_gdpa = next_gdpa;
        dev.destroy_device = (PFN_vkDestroyDevice)next_gdpa(d, "vkDestroyDevice");
        dev.cmd_draw = (PFN_vkCmdDraw)next_gdpa(d, "vkCmdDraw");
        dev.cmd_draw_indexed = (PFN_vkCmdDrawIndexed)next_gdpa(d, "vkCmdDrawIndexed");
        dev.create_buffer = (PFN_vkCreateBuffer)next_gdpa(d, "vkCreateBuffer");
        dev.create_image = (PFN_vkCreateImage)next_gdpa(d, "vkCreateImage");
        dev.destroy_image = (PFN_vkDestroyImage)next_gdpa(d, "vkDestroyImage");
        dev.create_image_view = (PFN_vkCreateImageView)next_gdpa(d, "vkCreateImageView");
        dev.destroy_image_view = (PFN_vkDestroyImageView)next_gdpa(d, "vkDestroyImageView");
        dev.create_shader_module = (PFN_vkCreateShaderModule)next_gdpa(d, "vkCreateShaderModule");
        dev.destroy_shader_module = (PFN_vkDestroyShaderModule)next_gdpa(d, "vkDestroyShaderModule");
        dev.create_dsl = (PFN_vkCreateDescriptorSetLayout)next_gdpa(d, "vkCreateDescriptorSetLayout");
        dev.destroy_dsl = (PFN_vkDestroyDescriptorSetLayout)next_gdpa(d, "vkDestroyDescriptorSetLayout");
        dev.create_pl = (PFN_vkCreatePipelineLayout)next_gdpa(d, "vkCreatePipelineLayout");
        dev.destroy_pl = (PFN_vkDestroyPipelineLayout)next_gdpa(d, "vkDestroyPipelineLayout");
        dev.create_compute_pipelines = (PFN_vkCreateComputePipelines)next_gdpa(d, "vkCreateComputePipelines");
        dev.destroy_pipeline = (PFN_vkDestroyPipeline)next_gdpa(d, "vkDestroyPipeline");
        dev.create_dpool = (PFN_vkCreateDescriptorPool)next_gdpa(d, "vkCreateDescriptorPool");
        dev.destroy_dpool = (PFN_vkDestroyDescriptorPool)next_gdpa(d, "vkDestroyDescriptorPool");
        dev.alloc_dsets = (PFN_vkAllocateDescriptorSets)next_gdpa(d, "vkAllocateDescriptorSets");
        dev.update_dsets = (PFN_vkUpdateDescriptorSets)next_gdpa(d, "vkUpdateDescriptorSets");
        dev.cmd_bind_pipeline = (PFN_vkCmdBindPipeline)next_gdpa(d, "vkCmdBindPipeline");
        dev.cmd_bind_dsets = (PFN_vkCmdBindDescriptorSets)next_gdpa(d, "vkCmdBindDescriptorSets");
        dev.cmd_push_constants = (PFN_vkCmdPushConstants)next_gdpa(d, "vkCmdPushConstants");
        dev.cmd_dispatch = (PFN_vkCmdDispatch)next_gdpa(d, "vkCmdDispatch");
        dev.cmd_pipeline_barrier = (PFN_vkCmdPipelineBarrier)next_gdpa(d, "vkCmdPipelineBarrier");
        dev.cmd_copy_buf_to_img = (PFN_vkCmdCopyBufferToImage)next_gdpa(d, "vkCmdCopyBufferToImage");
        dev.cmd_copy_buf_to_img2 = (PFN_vkCmdCopyBufferToImage2)next_gdpa(d, "vkCmdCopyBufferToImage2");
        dev.cmd_copy_buf_to_img2_khr = (PFN_vkCmdCopyBufferToImage2KHR)next_gdpa(d, "vkCmdCopyBufferToImage2KHR");
        store_device_data(&dev);
        layer_log("[vkCreateDevice] Device created (device=%p, BC1-BC7 ready)", (void*)d);
    }
    return res;
}

static VKAPI_ATTR void VKAPI_CALL mali_DestroyDevice(
    VkDevice device,
    const VkAllocationCallbacks* pAllocator) {
    void* key = device ? get_dispatch_key(device) : NULL;
    DeviceData dev;
    bool found = false;

    pthread_mutex_lock(&g_table_mutex);
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (g_devices[i].key == key) {
            dev = g_devices[i];
            memset(&g_devices[i], 0, sizeof(g_devices[i]));
            found = true;
            break;
        }
    }
    VkImageView orphan_views[MAX_CACHED_VIEWS * 4];
    uint32_t orphan_count = 0;
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (g_bcn_images[i].in_use && g_bcn_images[i].dev_key == key) {
            for (uint32_t v = 0; v < g_bcn_images[i].view_count && orphan_count < MAX_CACHED_VIEWS * 4; ++v) {
                orphan_views[orphan_count++] = g_bcn_images[i].views[v].view;
            }
            memset(&g_bcn_images[i], 0, sizeof(g_bcn_images[i]));
        }
    }
    pthread_mutex_unlock(&g_table_mutex);

    if (found) {
        if (dev.destroy_image_view) {
            for (uint32_t v = 0; v < orphan_count; ++v) {
                dev.destroy_image_view(device, orphan_views[v], NULL);
            }
        }
        for (int f = 0; f < BCN_FAMILY_COUNT; ++f) {
            if (dev.fam_pipe[f] && dev.destroy_pipeline) dev.destroy_pipeline(device, dev.fam_pipe[f], NULL);
            if (dev.fam_sm[f] && dev.destroy_shader_module) dev.destroy_shader_module(device, dev.fam_sm[f], NULL);
        }
        if (dev.bcn_dpool && dev.destroy_dpool) dev.destroy_dpool(device, dev.bcn_dpool, NULL);
        if (dev.bcn_pl && dev.destroy_pl) dev.destroy_pl(device, dev.bcn_pl, NULL);
        if (dev.bcn_dsl && dev.destroy_dsl) dev.destroy_dsl(device, dev.bcn_dsl, NULL);
        if (dev.destroy_device) dev.destroy_device(device, pAllocator);
    }
}

static VKAPI_ATTR VkResult VKAPI_CALL mali_CreateBuffer(
    VkDevice device,
    const VkBufferCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkBuffer* pBuffer) {
    DeviceData dev;
    if (!get_device_data(device, &dev) || !dev.create_buffer) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pCreateInfo && (pCreateInfo->usage & VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        VkBufferCreateInfo mod = *pCreateInfo;
        mod.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        return dev.create_buffer(device, &mod, pAllocator, pBuffer);
    }
    return dev.create_buffer(device, pCreateInfo, pAllocator, pBuffer);
}

static VKAPI_ATTR VkResult VKAPI_CALL mali_CreateImage(
    VkDevice device,
    const VkImageCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkImage* pImage) {
    DeviceData dev;
    if (!get_device_data(device, &dev) || !dev.create_image) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    BCnFormatInfo info;
    if (pCreateInfo && get_bcn_format_info(pCreateInfo->format, &info)) {
        VkImageCreateInfo mod = *pCreateInfo;
        mod.format = info.backing_format;
        mod.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        if (info.needs_mutable) {
            mod.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
        }
        VkResult res = dev.create_image(device, &mod, pAllocator, pImage);
        if (res == VK_SUCCESS && pImage && *pImage) {
            track_bcn_image(device, *pImage, pCreateInfo, &info);
            layer_log("[vkCreateImage] Rewrote BCn fmt=%d -> backing=%d storage=%d (%ux%u, mips=%u)",
                      (int)pCreateInfo->format, (int)info.backing_format,
                      (int)info.storage_format, pCreateInfo->extent.width,
                      pCreateInfo->extent.height, pCreateInfo->mipLevels);
        }
        return res;
    }

    return dev.create_image(device, pCreateInfo, pAllocator, pImage);
}

static VKAPI_ATTR void VKAPI_CALL mali_DestroyImage(
    VkDevice device,
    VkImage image,
    const VkAllocationCallbacks* pAllocator) {
    DeviceData dev;
    if (!get_device_data(device, &dev) || !dev.destroy_image) return;

    VkImageView views_to_destroy[MAX_CACHED_VIEWS];
    uint32_t vcount = 0;

    pthread_mutex_lock(&g_table_mutex);
    for (int i = 0; i < MAX_BCN_IMAGES; ++i) {
        if (g_bcn_images[i].in_use &&
            g_bcn_images[i].dev_key == dev.key &&
            g_bcn_images[i].image == image) {
            vcount = g_bcn_images[i].view_count;
            for (uint32_t v = 0; v < vcount; ++v) {
                views_to_destroy[v] = g_bcn_images[i].views[v].view;
            }
            memset(&g_bcn_images[i], 0, sizeof(g_bcn_images[i]));
            break;
        }
    }
    pthread_mutex_unlock(&g_table_mutex);

    if (dev.destroy_image_view) {
        for (uint32_t v = 0; v < vcount; ++v) {
            dev.destroy_image_view(device, views_to_destroy[v], NULL);
        }
    }
    dev.destroy_image(device, image, pAllocator);
}

static VKAPI_ATTR VkResult VKAPI_CALL mali_CreateImageView(
    VkDevice device,
    const VkImageViewCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkImageView* pView) {
    DeviceData dev;
    if (!get_device_data(device, &dev) || !dev.create_image_view) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    TrackedBCnImage img;
    if (pCreateInfo && is_tracked_bcn_image(dev.key, pCreateInfo->image, &img)) {
        VkImageViewCreateInfo mod = *pCreateInfo;
        BCnFormatInfo vinfo;
        if (get_bcn_format_info(pCreateInfo->format, &vinfo)) {
            mod.format = vinfo.backing_format;
        } else {
            mod.format = img.fmt_info.backing_format;
        }
        return dev.create_image_view(device, &mod, pAllocator, pView);
    }

    return dev.create_image_view(device, pCreateInfo, pAllocator, pView);
}

static void dispatch_bcn_decode_region(
    VkCommandBuffer commandBuffer,
    DeviceData* dev,
    const TrackedBCnImage* img,
    VkBuffer srcBuffer,
    VkImageLayout dstImageLayout,
    const VkBufferImageCopy* reg) {
    uint32_t mip = reg->imageSubresource.mipLevel;
    uint32_t base_layer = reg->imageSubresource.baseArrayLayer;
    uint32_t layer_count = reg->imageSubresource.layerCount ? reg->imageSubresource.layerCount : 1;
    uint32_t w = reg->imageExtent.width;
    uint32_t h = reg->imageExtent.height;
    if (w == 0 || h == 0) return;

    uint32_t row_blocks = reg->bufferRowLength ? ((reg->bufferRowLength + 3U) / 4U) : ((w + 3U) / 4U);
    uint32_t slice_blocks_y = reg->bufferImageHeight ? ((reg->bufferImageHeight + 3U) / 4U) : ((h + 3U) / 4U);
    uint64_t layer_stride_bytes = (uint64_t)row_blocks * (uint64_t)slice_blocks_y * (uint64_t)img->fmt_info.block_bytes;

    BCnFamily fam = img->fmt_info.family;
    VkPipeline pipe = dev->fam_pipe[fam];
    if (!pipe) return;

    for (uint32_t l = 0; l < layer_count; ++l) {
        uint32_t cur_layer = base_layer + l;
        VkImageView view = get_or_create_bcn_storage_view(dev, img, mip, cur_layer);
        if (!view) continue;

        VkDescriptorSetAllocateInfo dsai;
        memset(&dsai, 0, sizeof(dsai));
        dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        dsai.descriptorPool = dev->bcn_dpool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &dev->bcn_dsl;

        VkDescriptorSet dset = VK_NULL_HANDLE;
        if (dev->alloc_dsets(dev->device, &dsai, &dset) != VK_SUCCESS) {
            layer_log("[BCn] vkAllocateDescriptorSets failed");
            continue;
        }

        VkDescriptorBufferInfo dbi = { .buffer = srcBuffer, .offset = 0, .range = VK_WHOLE_SIZE };
        VkDescriptorImageInfo dii = { .sampler = VK_NULL_HANDLE, .imageView = view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL };

        VkWriteDescriptorSet writes[2];
        memset(writes, 0, sizeof(writes));
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = dset;
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[0].pBufferInfo = &dbi;

        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = dset;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        writes[1].pImageInfo = &dii;

        dev->update_dsets(dev->device, 2, writes, 0, NULL);

        VkImageMemoryBarrier bar;
        memset(&bar, 0, sizeof(bar));
        bar.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        bar.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        bar.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        bar.oldLayout = dstImageLayout;
        bar.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        bar.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        bar.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        bar.image = img->image;
        bar.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        bar.subresourceRange.baseMipLevel = mip;
        bar.subresourceRange.levelCount = 1;
        bar.subresourceRange.baseArrayLayer = cur_layer;
        bar.subresourceRange.layerCount = 1;

        dev->cmd_pipeline_barrier(commandBuffer,
            VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0, 0, NULL, 0, NULL, 1, &bar);

        dev->cmd_bind_pipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
        dev->cmd_bind_dsets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, dev->bcn_pl, 0, 1, &dset, 0, NULL);

        BCnPushConstants pc;
        pc.src_word_offset = (uint32_t)((reg->bufferOffset + l * layer_stride_bytes) / 4ULL);
        pc.img_width = w;
        pc.img_height = h;
        pc.row_stride_blocks = row_blocks;
        pc.dst_offset_x = (uint32_t)reg->imageOffset.x;
        pc.dst_offset_y = (uint32_t)reg->imageOffset.y;
        pc.mode_flags = img->fmt_info.mode_flags;

        dev->cmd_push_constants(commandBuffer, dev->bcn_pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
        dev->cmd_dispatch(commandBuffer, (w + 3U) / 4U, (h + 3U) / 4U, 1);

        bar.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        bar.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        bar.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        bar.newLayout = dstImageLayout;

        dev->cmd_pipeline_barrier(commandBuffer,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0, 0, NULL, 0, NULL, 1, &bar);
    }
}

static VKAPI_ATTR void VKAPI_CALL mali_CmdCopyBufferToImage(
    VkCommandBuffer commandBuffer,
    VkBuffer srcBuffer,
    VkImage dstImage,
    VkImageLayout dstImageLayout,
    uint32_t regionCount,
    const VkBufferImageCopy* pRegions) {
    DeviceData dev;
    if (!get_device_data(commandBuffer, &dev)) return;

    TrackedBCnImage img;
    if (!is_tracked_bcn_image(dev.key, dstImage, &img)) {
        if (dev.cmd_copy_buf_to_img) {
            dev.cmd_copy_buf_to_img(commandBuffer, srcBuffer, dstImage, dstImageLayout, regionCount, pRegions);
        }
        return;
    }

    if (!ensure_bcn_pipeline(dev.key, img.fmt_info.family, &dev)) return;
    for (uint32_t r = 0; r < regionCount; ++r) {
        dispatch_bcn_decode_region(commandBuffer, &dev, &img, srcBuffer, dstImageLayout, &pRegions[r]);
    }
}

static VKAPI_ATTR void VKAPI_CALL mali_CmdCopyBufferToImage2(
    VkCommandBuffer commandBuffer,
    const VkCopyBufferToImageInfo2* pCopyBufferToImageInfo) {
    if (!pCopyBufferToImageInfo) return;
    DeviceData dev;
    if (!get_device_data(commandBuffer, &dev)) return;

    TrackedBCnImage img;
    if (!is_tracked_bcn_image(dev.key, pCopyBufferToImageInfo->dstImage, &img)) {
        if (dev.cmd_copy_buf_to_img2) {
            dev.cmd_copy_buf_to_img2(commandBuffer, pCopyBufferToImageInfo);
        } else if (dev.cmd_copy_buf_to_img2_khr) {
            dev.cmd_copy_buf_to_img2_khr(commandBuffer, pCopyBufferToImageInfo);
        }
        return;
    }

    if (!ensure_bcn_pipeline(dev.key, img.fmt_info.family, &dev)) return;
    for (uint32_t r = 0; r < pCopyBufferToImageInfo->regionCount; ++r) {
        const VkBufferImageCopy2* r2 = &pCopyBufferToImageInfo->pRegions[r];
        VkBufferImageCopy r1;
        r1.bufferOffset = r2->bufferOffset;
        r1.bufferRowLength = r2->bufferRowLength;
        r1.bufferImageHeight = r2->bufferImageHeight;
        r1.imageSubresource = r2->imageSubresource;
        r1.imageOffset = r2->imageOffset;
        r1.imageExtent = r2->imageExtent;
        dispatch_bcn_decode_region(commandBuffer, &dev, &img,
                                   pCopyBufferToImageInfo->srcBuffer,
                                   pCopyBufferToImageInfo->dstImageLayout, &r1);
    }
}

static VKAPI_ATTR void VKAPI_CALL mali_CmdDrawMultiEXT(
    VkCommandBuffer commandBuffer,
    uint32_t drawCount,
    const VkMultiDrawInfoEXT* pVertexInfo,
    uint32_t instanceCount,
    uint32_t firstInstance,
    uint32_t stride) {
    if (drawCount == 0 || !pVertexInfo) return;
    DeviceData dev;
    if (!get_device_data(commandBuffer, &dev) || !dev.cmd_draw) return;

    const uint8_t* ptr = (const uint8_t*)pVertexInfo;
    for (uint32_t i = 0; i < drawCount; ++i) {
        const VkMultiDrawInfoEXT* info = (const VkMultiDrawInfoEXT*)(ptr + (size_t)i * stride);
        dev.cmd_draw(commandBuffer, info->vertexCount, instanceCount, info->firstVertex, firstInstance);
    }
}

static VKAPI_ATTR void VKAPI_CALL mali_CmdDrawMultiIndexedEXT(
    VkCommandBuffer commandBuffer,
    uint32_t drawCount,
    const VkMultiDrawIndexedInfoEXT* pIndexInfo,
    uint32_t instanceCount,
    uint32_t firstInstance,
    uint32_t stride,
    const int32_t* pVertexOffset) {
    if (drawCount == 0 || !pIndexInfo) return;
    DeviceData dev;
    if (!get_device_data(commandBuffer, &dev) || !dev.cmd_draw_indexed) return;

    const uint8_t* ptr = (const uint8_t*)pIndexInfo;
    for (uint32_t i = 0; i < drawCount; ++i) {
        const VkMultiDrawIndexedInfoEXT* info =
            (const VkMultiDrawIndexedInfoEXT*)(ptr + (size_t)i * stride);
        int32_t vertex_offset = pVertexOffset ? *pVertexOffset : info->vertexOffset;
        dev.cmd_draw_indexed(commandBuffer, info->indexCount, instanceCount,
                             info->firstIndex, vertex_offset, firstInstance);
    }
}

LAYER_EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(
    VkDevice device,
    const char* pName) {
    if (!pName) return NULL;

    if (strcmp(pName, "vkGetDeviceProcAddr") == 0)
        return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (strcmp(pName, "vkDestroyDevice") == 0)
        return (PFN_vkVoidFunction)mali_DestroyDevice;
    if (strcmp(pName, "vkCreateBuffer") == 0)
        return (PFN_vkVoidFunction)mali_CreateBuffer;
    if (strcmp(pName, "vkCreateImage") == 0)
        return (PFN_vkVoidFunction)mali_CreateImage;
    if (strcmp(pName, "vkDestroyImage") == 0)
        return (PFN_vkVoidFunction)mali_DestroyImage;
    if (strcmp(pName, "vkCreateImageView") == 0)
        return (PFN_vkVoidFunction)mali_CreateImageView;
    if (strcmp(pName, "vkCmdCopyBufferToImage") == 0)
        return (PFN_vkVoidFunction)mali_CmdCopyBufferToImage;
    if (strcmp(pName, "vkCmdCopyBufferToImage2") == 0 ||
        strcmp(pName, "vkCmdCopyBufferToImage2KHR") == 0)
        return (PFN_vkVoidFunction)mali_CmdCopyBufferToImage2;
    if (strcmp(pName, "vkCmdDrawMultiEXT") == 0)
        return (PFN_vkVoidFunction)mali_CmdDrawMultiEXT;
    if (strcmp(pName, "vkCmdDrawMultiIndexedEXT") == 0)
        return (PFN_vkVoidFunction)mali_CmdDrawMultiIndexedEXT;

    DeviceData dev;
    if (get_device_data(device, &dev) && dev.next_gdpa) {
        return dev.next_gdpa(device, pName);
    }
    return NULL;
}

LAYER_EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(
    VkInstance instance,
    const char* pName) {
    if (!pName) return NULL;

    if (strcmp(pName, "vkGetInstanceProcAddr") == 0)
        return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    if (strcmp(pName, "vkCreateInstance") == 0)
        return (PFN_vkVoidFunction)mali_CreateInstance;
    if (strcmp(pName, "vkDestroyInstance") == 0)
        return (PFN_vkVoidFunction)mali_DestroyInstance;
    if (strcmp(pName, "vkEnumerateInstanceLayerProperties") == 0)
        return (PFN_vkVoidFunction)vkEnumerateInstanceLayerProperties;
    if (strcmp(pName, "vkEnumerateInstanceExtensionProperties") == 0)
        return (PFN_vkVoidFunction)vkEnumerateInstanceExtensionProperties;
    if (strcmp(pName, "vkEnumerateDeviceLayerProperties") == 0)
        return (PFN_vkVoidFunction)vkEnumerateDeviceLayerProperties;
    if (strcmp(pName, "vkEnumerateDeviceExtensionProperties") == 0)
        return (PFN_vkVoidFunction)vkEnumerateDeviceExtensionProperties;
    if (strcmp(pName, "vkCreateDevice") == 0)
        return (PFN_vkVoidFunction)mali_CreateDevice;
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures") == 0)
        return (PFN_vkVoidFunction)mali_GetPhysicalDeviceFeatures;
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures2") == 0)
        return (PFN_vkVoidFunction)mali_GetPhysicalDeviceFeatures2;
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures2KHR") == 0)
        return (PFN_vkVoidFunction)mali_GetPhysicalDeviceFeatures2KHR;
    if (strcmp(pName, "vkGetPhysicalDeviceProperties2") == 0)
        return (PFN_vkVoidFunction)mali_GetPhysicalDeviceProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceProperties2KHR") == 0)
        return (PFN_vkVoidFunction)mali_GetPhysicalDeviceProperties2KHR;
    if (strcmp(pName, "vkGetPhysicalDeviceFormatProperties") == 0)
        return (PFN_vkVoidFunction)mali_GetPhysicalDeviceFormatProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceFormatProperties2") == 0)
        return (PFN_vkVoidFunction)mali_GetPhysicalDeviceFormatProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceFormatProperties2KHR") == 0)
        return (PFN_vkVoidFunction)mali_GetPhysicalDeviceFormatProperties2KHR;

    if (strcmp(pName, "vkGetDeviceProcAddr") == 0)
        return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (strcmp(pName, "vkDestroyDevice") == 0)
        return (PFN_vkVoidFunction)mali_DestroyDevice;
    if (strcmp(pName, "vkCreateBuffer") == 0)
        return (PFN_vkVoidFunction)mali_CreateBuffer;
    if (strcmp(pName, "vkCreateImage") == 0)
        return (PFN_vkVoidFunction)mali_CreateImage;
    if (strcmp(pName, "vkDestroyImage") == 0)
        return (PFN_vkVoidFunction)mali_DestroyImage;
    if (strcmp(pName, "vkCreateImageView") == 0)
        return (PFN_vkVoidFunction)mali_CreateImageView;
    if (strcmp(pName, "vkCmdCopyBufferToImage") == 0)
        return (PFN_vkVoidFunction)mali_CmdCopyBufferToImage;
    if (strcmp(pName, "vkCmdCopyBufferToImage2") == 0 ||
        strcmp(pName, "vkCmdCopyBufferToImage2KHR") == 0)
        return (PFN_vkVoidFunction)mali_CmdCopyBufferToImage2;
    if (strcmp(pName, "vkCmdDrawMultiEXT") == 0)
        return (PFN_vkVoidFunction)mali_CmdDrawMultiEXT;
    if (strcmp(pName, "vkCmdDrawMultiIndexedEXT") == 0)
        return (PFN_vkVoidFunction)mali_CmdDrawMultiIndexedEXT;

    InstanceData inst;
    if (get_instance_data(instance, &inst) && inst.next_gipa) {
        return inst.next_gipa(instance, pName);
    }
    return NULL;
}

LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(
    VkNegotiateLayerInterface* pVersionStruct) {
    if (!pVersionStruct || pVersionStruct->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pVersionStruct->loaderLayerInterfaceVersion > 2) {
        pVersionStruct->loaderLayerInterfaceVersion = 2;
    }
    pVersionStruct->pfnGetInstanceProcAddr = vkGetInstanceProcAddr;
    pVersionStruct->pfnGetDeviceProcAddr = vkGetDeviceProcAddr;
    pVersionStruct->pfnGetPhysicalDeviceProcAddr = NULL;
    return VK_SUCCESS;
}
