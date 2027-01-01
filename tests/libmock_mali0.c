/*
 * Copyright (c) 2026-2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * LD_PRELOAD userspace /dev/mali0 kernel mock for offline multi-architecture
 * verification of the stripped production vulkan.panvk_kbase.so across
 * Bifrost v7, Valhall JM v9, and CSF v10-v14 profiles.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct {
    const char *name;
    bool is_csf;
    uint16_t ver_maj, ver_min;
    uint64_t gpu_id;
    uint64_t shader_present;
    uint64_t l2_features;
    uint32_t tiler_features;
    uint32_t mem_features;
    uint32_t mmu_features;
    uint32_t tex_features[4];
    uint32_t max_threads;
    uint32_t afbc_features;
} MockProfile;

static const MockProfile g_profiles[] = {
    /* 1. v7 JM: Mali-G52 r1 / Kirin 990 G76 (PAN_PROD_ID(7,4,2) = 0x7402) */
    { "v7_g52",  false, 11, 16, 0x74020000ULL, 0x3,   0x07110206ULL, 0x809, 0x1, 0x2830, {0x3fff0000, 0, 0, 0}, 512,  0 },
    /* 2. v9 JM: Exynos 2100 / Tensor G1 Mali-G78 (PAN_PROD_ID(9,2,1) = 0x9201 or 0x9202) */
    { "v9_g78",  false, 11, 0,  0x92020010ULL, 0x3ff, 0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000, 0, 0, 0}, 1024, 0 },
    /* 3. v10 CSF: Dimensity 8100 Mali-G610 / Tensor G2 G710 (PAN_PROD_ID(10,8,7) = 0xa867 -> 0xa807) */
    { "v10_g610", true,  1, 15, 0xa8070000ULL, 0x3f,  0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000, 0, 0, 0}, 1024, 1 },
    /* 4. v11 CSF: Dimensity 8300 Mali-G615 / Tensor G3-G4 G715 (PAN_PROD_ID(11,8,3) = 0xb803) */
    { "v11_g615", true,  1, 20, 0xb8030000ULL, 0x3f,  0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000, 0, 0, 0}, 1024, 1 },
    /* 5. v12 CSF: Dimensity 9300 Immortalis-G720 (PAN_PROD_ID(12,8,0) = 0xc800) */
    { "v12_g720", true,  1, 25, 0xc8000000ULL, 0xfff, 0x08130206ULL, 0x809, 0x1, 0x2830, {0x3fff0000, 0, 0, 0}, 2048, 1 },
    /* 6. v13 CSF: Dimensity 9400 Immortalis-G925 (PAN_PROD_ID(13,8,0) = 0xd800) */
    { "v13_g925", true,  1, 30, 0xd8000000ULL, 0xfff, 0x08130206ULL, 0x809, 0x1, 0x2830, {0x3fff0000, 0, 0, 0}, 2048, 1 },
    /* 7. v14 CSF: Dimensity 9500 Mali-G1-Ultra (PAN_PROD_ID(14,8,0) = 0xe800) */
    { "v14_g1u",  true,  1, 35, 0xe8000000ULL, 0xfff, 0x08130206ULL, 0x809, 0x1, 0x2830, {0x3fff0000, 0, 0, 0}, 2048, 1 },
};

static int g_mock_fds[32];
static int g_mock_fd_count = 0;
static uint64_t g_next_va = 0x100000000ULL;
static int g_last_csf_tiler_ir = -1;

static const MockProfile *get_profile(void) {
    const char *p = getenv("PARSNIP_MOCK_PROFILE");
    if (!p || !p[0]) return &g_profiles[0];
    for (size_t i = 0; i < sizeof(g_profiles)/sizeof(g_profiles[0]); ++i)
        if (strcmp(g_profiles[i].name, p) == 0) return &g_profiles[i];
    return &g_profiles[0];
}

static bool is_mock_fd(int fd) {
    for (int i = 0; i < g_mock_fd_count; ++i)
        if (g_mock_fds[i] == fd) return true;
    return false;
}

static void add_mock_fd(int fd) {
    if (fd >= 0 && g_mock_fd_count < 32) g_mock_fds[g_mock_fd_count++] = fd;
}

static void del_mock_fd(int fd) {
    for (int i = 0; i < g_mock_fd_count; ++i) {
        if (g_mock_fds[i] == fd) {
            g_mock_fds[i] = g_mock_fds[--g_mock_fd_count];
            return;
        }
    }
}

static int (*real_open)(const char *, int, ...) = NULL;
static int (*real_openat)(int, const char *, int, ...) = NULL;
static int (*real_ioctl)(int, int, ...) = NULL;
static void *(*real_mmap)(void *, size_t, int, int, int, off_t) = NULL;
static int (*real_close)(int) = NULL;

static void init_syms(void) {
    if (!real_open)   real_open   = dlsym(RTLD_NEXT, "open");
    if (!real_openat) real_openat = dlsym(RTLD_NEXT, "openat");
    if (!real_ioctl)  real_ioctl  = dlsym(RTLD_NEXT, "ioctl");
    if (!real_mmap)   real_mmap   = dlsym(RTLD_NEXT, "mmap");
    if (!real_close)  real_close  = dlsym(RTLD_NEXT, "close");
}

static void put_prop(uint8_t *buf, size_t *off, uint32_t pid, uint64_t val, uint32_t sz_code) {
    uint32_t hdr = (pid << 2) | (sz_code & 3U);
    uint32_t bytes = 1U << (sz_code & 3U);
    memcpy(buf + *off, &hdr, 4); *off += 4;
    memcpy(buf + *off, &val, bytes); *off += bytes;
}

static size_t build_gpuprops(const MockProfile *mp, uint8_t *buf) {
    size_t off = 0;
    put_prop(buf, &off, 25, mp->shader_present, 3);
    put_prop(buf, &off, 29, mp->l2_features, 3);
    put_prop(buf, &off, 31, mp->mem_features, 2);
    put_prop(buf, &off, 32, mp->mmu_features, 2);
    put_prop(buf, &off, 51, mp->tiler_features, 2);
    put_prop(buf, &off, 52, mp->tex_features[0], 2);
    put_prop(buf, &off, 53, mp->tex_features[1], 2);
    put_prop(buf, &off, 54, mp->tex_features[2], 2);
    put_prop(buf, &off, 81, mp->tex_features[3], 2);
    put_prop(buf, &off, 55, mp->gpu_id, 3);
    put_prop(buf, &off, 56, mp->max_threads, 2);
    put_prop(buf, &off, 57, mp->max_threads, 2);
    put_prop(buf, &off, 59, (8U << 24) | 16384U, 2);
    put_prop(buf, &off, 62, 1U, 2);
    put_prop(buf, &off, 82, mp->afbc_features, 2);
    put_prop(buf, &off, 84, mp->max_threads, 2);
    return off;
}

int open(const char *path, int flags, ...) {
    init_syms();
    mode_t mode = 0;
    if (flags & O_CREAT) { va_list ap; va_start(ap, flags); mode = (mode_t)va_arg(ap, int); va_end(ap); }
    if (path && strncmp(path, "/dev/mali", 9) == 0) {
        int fd = real_open("/dev/null", O_RDWR | O_CLOEXEC);
        add_mock_fd(fd);
        return fd;
    }
    return real_open(path, flags, mode);
}

int openat(int dirfd, const char *path, int flags, ...) {
    init_syms();
    mode_t mode = 0;
    if (flags & O_CREAT) { va_list ap; va_start(ap, flags); mode = (mode_t)va_arg(ap, int); va_end(ap); }
    if (path && strncmp(path, "/dev/mali", 9) == 0) {
        int fd = real_open("/dev/null", O_RDWR | O_CLOEXEC);
        add_mock_fd(fd);
        return fd;
    }
    return real_openat(dirfd, path, flags, mode);
}

int close(int fd) {
    init_syms();
    if (is_mock_fd(fd)) del_mock_fd(fd);
    return real_close(fd);
}

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off) {
    init_syms();
    if (is_mock_fd(fd)) {
        return real_mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    }
    return real_mmap(addr, len, prot, flags, fd, off);
}

int ioctl(int fd, int req, ...) {
    init_syms();
    va_list ap; va_start(ap, req); void *arg = va_arg(ap, void *); va_end(ap);
    if (!is_mock_fd(fd)) return real_ioctl(fd, req, arg);

    const MockProfile *mp = get_profile();
    uint32_t nr = _IOC_NR((unsigned long)(uint32_t)req);

    if (nr == 0x00) { /* KBASE_IOCTL_VERSION_CHECK (JM) */
        if (mp->is_csf) { errno = ENOTTY; return -1; }
        struct { uint16_t major, minor; } *v = arg;
        v->major = mp->ver_maj; v->minor = mp->ver_min;
        return 0;
    }
    if (nr == 0x34) { /* KBASE_IOCTL_VERSION_CHECK_CSF */
        if (!mp->is_csf) { errno = EPERM; return -1; }
        struct { uint16_t major, minor; } *v = arg;
        v->major = mp->ver_maj; v->minor = mp->ver_min;
        return 0;
    }
    if (nr == 0x01 || nr == 0x26 || nr == 0x07 || nr == 0x14 || nr == 0x02) {
        /* SET_FLAGS, MEM_EXEC_INIT, MEM_FREE, MEM_SYNC, JOB_SUBMIT */
        return 0;
    }
    if (nr == 0x03) { /* KBASE_IOCTL_GET_GPUPROPS */
        struct { uint64_t buffer; uint32_t size; uint32_t flags; } *gp = arg;
        uint8_t tmp[512];
        size_t sz = build_gpuprops(mp, tmp);
        if (gp->size == 0 || gp->buffer == 0) return (int)sz;
        size_t cp = gp->size < sz ? gp->size : sz;
        memcpy((void *)(uintptr_t)gp->buffer, tmp, cp);
        return 0;
    }
    if (nr == 0x05) { /* KBASE_IOCTL_MEM_ALLOC */
        struct { uint64_t a, b, c, d; } *m = arg;
        uint64_t pages = m->a ? m->a : 1;
        uint64_t va = __sync_fetch_and_add(&g_next_va, (pages + 1) * 4096ULL);
        m->b = va; /* out.gpu_va at offset 8 */
        return 0;
    }
    if (nr == 0x40) { /* CS_QUEUE_GROUP_CREATE */
        uint32_t ir_flag = 0;
        memcpy(&ir_flag, (uint8_t *)arg + 40, 4);
        g_last_csf_tiler_ir = (int)ir_flag;
        const char *f = getenv("PARSNIP_MOCK_IR_FILE");
        if (f && f[0]) { FILE *fp = fopen(f, "w"); if (fp) { fprintf(fp, "%d\n", g_last_csf_tiler_ir); fclose(fp); } }
        return 0;
    }
    if (nr == 0x43) { /* CS_TILER_HEAP_INIT */
        return 0;
    }
    return 0;
}
