/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define KBASE_IOCTL_VERSION_CHECK 0xc0048000U
#define KBASE_IOCTL_SET_FLAGS     0x40048001U
#define KBASE_IOCTL_GET_GPUPROPS  0x40108003U
#define KBASE_IOCTL_MEM_ALLOC     0xc0208005U
#define KBASE_IOCTL_MEM_FREE      0x40088007U

struct kbase_ioctl_version_check {
    uint16_t major;
    uint16_t minor;
};
_Static_assert(sizeof(struct kbase_ioctl_version_check) == 4, "version_check size");

struct kbase_ioctl_set_flags {
    uint32_t create_flags;
};
_Static_assert(sizeof(struct kbase_ioctl_set_flags) == 4, "set_flags size");

struct kbase_ioctl_get_gpuprops {
    uint64_t buffer;
    uint32_t size;
    uint32_t flags;
};
_Static_assert(sizeof(struct kbase_ioctl_get_gpuprops) == 16, "get_gpuprops size");

union kbase_ioctl_mem_alloc {
    struct {
        uint64_t va_pages;
        uint64_t commit_pages;
        uint64_t extent;
        uint64_t flags;
    } in;
    struct {
        uint64_t flags;
        uint64_t gpu_va;
    } out;
};
_Static_assert(sizeof(union kbase_ioctl_mem_alloc) == 32, "mem_alloc size");

struct kbase_ioctl_mem_free {
    uint64_t gpu_addr;
};
_Static_assert(sizeof(struct kbase_ioctl_mem_free) == 8, "mem_free size");

static const char* prop_name(uint32_t id) {
    switch (id) {
        case 1:  return "PRODUCT_ID";
        case 2:  return "VERSION_STATUS";
        case 3:  return "MINOR_REVISION";
        case 4:  return "MAJOR_REVISION";
        case 13: return "L2_LINE_SIZE";
        case 15: return "L2_CACHE_SIZE";
        case 16: return "NUM_L2_SLICES";
        case 55: return "RAW_GPU_ID";
        case 67: return "RAW_SHADER_PRESENT";
        case 68: return "RAW_TILER_PRESENT";
        case 69: return "RAW_L2_PRESENT";
        default: return NULL;
    }
}

int main(void) {
    printf("=== 1. Open /dev/mali0 ===\n");
    int fd = open("/dev/mali0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "ERROR: open(/dev/mali0) failed: %s (%d)\n", strerror(errno), errno);
        return 1;
    }
    printf("Opened /dev/mali0 -> fd=%d\n", fd);

    printf("\n=== 2. KBASE_IOCTL_VERSION_CHECK (0xc0048000) ===\n");
    struct kbase_ioctl_version_check ver = { .major = 11, .minor = 0 };
    int ret = ioctl(fd, (int)KBASE_IOCTL_VERSION_CHECK, &ver);
    printf("ret=%d (errno=%d: %s) | kernel kbase version: %u.%u\n",
           ret, ret < 0 ? errno : 0, ret < 0 ? strerror(errno) : "OK",
           ver.major, ver.minor);

    printf("\n=== 3. KBASE_IOCTL_SET_FLAGS (0x40048001) ===\n");
    struct kbase_ioctl_set_flags sflags = { .create_flags = 0 };
    ret = ioctl(fd, (int)KBASE_IOCTL_SET_FLAGS, &sflags);
    printf("ret=%d (errno=%d: %s)\n",
           ret, ret < 0 ? errno : 0, ret < 0 ? strerror(errno) : "OK");

    printf("\n=== 4. KBASE_IOCTL_GET_GPUPROPS (0x40108003) ===\n");
    struct kbase_ioctl_get_gpuprops gprops = { .buffer = 0, .size = 0, .flags = 0 };
    int prop_sz = ioctl(fd, (int)KBASE_IOCTL_GET_GPUPROPS, &gprops);
    printf("Query size -> ret=%d bytes\n", prop_sz);
    if (prop_sz > 0) {
        uint8_t* pbuf = (uint8_t*)calloc(1, (size_t)prop_sz);
        if (!pbuf) {
            fprintf(stderr, "ERROR: calloc(%d) failed\n", prop_sz);
            close(fd);
            return 1;
        }
        gprops.buffer = (uint64_t)(uintptr_t)pbuf;
        gprops.size = (uint32_t)prop_sz;
        gprops.flags = 0;
        int prop_ret = ioctl(fd, (int)KBASE_IOCTL_GET_GPUPROPS, &gprops);
        printf("Read props -> ret=%d bytes\n", prop_ret);

        FILE* outf = fopen("/data/local/tmp/mali_re/gpuprops.bin", "wb");
        if (outf) {
            fwrite(pbuf, 1, (size_t)prop_sz, outf);
            fclose(outf);
            printf("Saved raw bytes to /data/local/tmp/mali_re/gpuprops.bin\n");
        }

        size_t off = 0;
        uint32_t count = 0;
        printf("Decoded key GPU properties:\n");
        while (off + 4 <= (size_t)prop_sz) {
            uint32_t hdr = 0;
            memcpy(&hdr, pbuf + off, 4);
            off += 4;
            uint32_t prop_id = hdr >> 2;
            uint32_t val_size = 1U << (hdr & 3U);
            if (off + val_size > (size_t)prop_sz) {
                fprintf(stderr, "WARN: truncated property at off=%zu (id=%u, size=%u)\n",
                        off, prop_id, val_size);
                break;
            }
            uint64_t val = 0;
            memcpy(&val, pbuf + off, val_size);
            off += val_size;
            count++;

            const char* name = prop_name(prop_id);
            if (name) {
                printf("  [%2u] %-20s = %llu (0x%llx, %u bytes)\n",
                       prop_id, name,
                       (unsigned long long)val, (unsigned long long)val, val_size);
            }
        }
        printf("Total properties parsed: %u (consumed %zu / %d bytes)\n", count, off, prop_sz);
        free(pbuf);
    } else {
        printf("GET_GPUPROPS failed: errno=%d (%s)\n", errno, strerror(errno));
    }

    printf("\n=== 5. KBASE_IOCTL_MEM_ALLOC (0xc0208005) & MEM_FREE (0x40088007) ===\n");
    union kbase_ioctl_mem_alloc mem;
    memset(&mem, 0, sizeof(mem));
    mem.in.va_pages = 1;
    mem.in.commit_pages = 1;
    mem.in.extent = 0;
    mem.in.flags = 0x0000000FULL; /* CPU_RD | CPU_WR | GPU_RD | GPU_WR */

    ret = ioctl(fd, (int)KBASE_IOCTL_MEM_ALLOC, &mem);
    printf("MEM_ALLOC (1 page, 4 KB) -> ret=%d (errno=%d: %s)\n",
           ret, ret < 0 ? errno : 0, ret < 0 ? strerror(errno) : "OK");
    if (ret == 0) {
        printf("  returned gpu_va = 0x%016llx\n", (unsigned long long)mem.out.gpu_va);
        printf("  returned flags  = 0x%016llx\n", (unsigned long long)mem.out.flags);

        struct kbase_ioctl_mem_free mfree = { .gpu_addr = mem.out.gpu_va };
        int fret = ioctl(fd, (int)KBASE_IOCTL_MEM_FREE, &mfree);
        printf("MEM_FREE (0x%016llx) -> ret=%d (errno=%d: %s)\n",
               (unsigned long long)mfree.gpu_addr,
               fret, fret < 0 ? errno : 0, fret < 0 ? strerror(errno) : "OK");
    }

    close(fd);
    return 0;
}
