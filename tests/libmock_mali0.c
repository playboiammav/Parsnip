/*
 * Copyright (c) 2027 Ammar Ashraf
 * SPDX-License-Identifier: MIT
 *
 * STRICT Real-Vendor ABI Enforcing /dev/mali0 Mock Kernel (LD_PRELOAD).
 * Enforces exact ioctl numbers, _IOC_SIZE(), field offsets, non-zero CSF
 * group/tiler fields, BASE_MEM_* flags, and MEM_ALLOC_EX fallback discovered
 * across 24 open-source Linux kernel mali_kbase trees.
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
    uint64_t gpu_features;
    /* Strict CSF ABI enforcement parameters (0 = N/A for JM) */
    uint32_t csf_grp_nr;     /* 58 or 42 */
    uint32_t csf_grp_sz;     /* 112, 40, or 32 */
    uint32_t csf_tiler_sz;   /* 24 or 16 (at nr=48) */
    bool force_alloc_ex;     /* reject nr=5 MEM_ALLOC with ENOTTY -> require nr=59 (64B) MEM_ALLOC_EX */
    bool reject_coherent_local; /* Exynos 9610 kernel 4.14 rejects BASE_MEM_COHERENT_LOCAL (0x800) */
    bool reject_exec_init;      /* Exynos 9610 kernel 4.14 rejects KBASE_IOCTL_MEM_EXEC_INIT (ENOTTY) */
} MockProfile;

static const MockProfile g_profiles[] = {
    /* 1. MediaTek Helio G99 / Dimensity JM (v9, Mali-G57 MC2, r32p1) */
    { "mtk_g57_jm",   false, 11,  0, 0x90930010ULL, 0x5,   0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0},  512, 0, 0, 0, 0, 0, false, false, false },
    /* 1b. Mali-G77 Valhall JM (v9, Exynos 990 / Dimensity 1000+, 0x9080) */
    { "mali_g77_v9",  false, 11,  0, 0x90800010ULL, 0x1ff, 0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 1024, 0, 0, 0, 0, 0, false, false, false },
    /* 1c. Mali-G72 Bifrost JM (v6, Exynos 9810 / Kirin 970, 0x6221) */
    { "mali_g72_v6",  false, 11,  0, 0x62210000ULL, 0xfff, 0x07110206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0},  512, 0, 0, 0, 0, 0, false, false, false },
    /* 1d. Samsung Galaxy A50 (Exynos 9610, Mali-G72 MP3, Bifrost v6, kernel 4.14, Android 11) */
    { "exynos9610_g72_v6_a11", false, 11, 14, 0x62210000ULL, 0x7, 0x07110206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 512, 0, 0, 0, 0, 0, false, true, true },
    /* 2. MediaTek Dimensity CSF (v11, Mali-G615, r44p0 Duchamp: nr=58 112B, nr=48 24B, MEM_ALLOC_EX 64B) */
    { "mtk_g615_csf",   true,   1, 20, 0xb8030000ULL, 0x3f,  0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 1024, 1, 0, 58, 112, 24, true, false, false },
    /* 2b. MediaTek Dimensity 9300+ MT6989 rothko (v12 CSF, Immortalis-G720, r44p1/r52p0: nr=58 112B, nr=48 24B, MEM_ALLOC_EX 64B) */
    { "mtk_mt6989_g720",true,   1, 25, 0xc8000000ULL, 0xfff, 0x08130206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 2048, 1, 0, 58, 112, 24, true, false, false },
    /* 3. Google Tensor G1 (v9 JM, Mali-G78, r32p1-00pxl1) */
    { "tensor_g1_jm", false, 11,  0, 0x92020010ULL, 0xffff,0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 1024, 0, 0, 0, 0, 0, false, false, false },
    /* 4. Google Tensor G2 (v10 CSF, Mali-G710, r38p1: nr=58 40B, nr=48 24B) */
    { "tensor_g2_csf",true,   1, 15, 0xa8020000ULL, 0x7f,  0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 1024, 1, 0, 58,  40, 24, false, false, false },
    /* 5. Google Tensor G3/G4 (v11 CSF, Mali-G715, r47p0/r52p0: nr=58 112B, nr=48 24B) */
    { "tensor_g4_csf",true,   1, 25, 0xb8020000ULL, 0x7f,  0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 1024, 1, 0, 58, 112, 24, false, false, false },
    /* 6. Samsung Exynos 1380 (v9 JM, Mali-G68, r38p1/r44p0) */
    { "exynos_1380",  false, 11,  0, 0x92040000ULL, 0x1f,  0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 1024, 0, 0, 0, 0, 0, false, false, false },
    /* 7. Huawei Kirin 990 (v7 JM, Mali-G76, kirin56 56B atom, TS=0) */
    { "kirin_990",    false, 11, 16, 0x72010000ULL, 0xffff,0x07110206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0},  512, 0, 0, 0, 0, 0, false, false, false },
    /* 8. Unisoc UMS9230 T606 (v9 JM, Mali-G57, r40p0) */
    { "unisoc_t606",  false, 11,  0, 0x90910000ULL, 0x1,   0x08110206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0},  512, 0, 0, 0, 0, 0, false, false, false },
    /* 9. Amlogic / ChromeOS Bifrost (v7 JM, Mali-G52 r1, r32p1) */
    { "amlogic_g52",  false, 11,  0, 0x74020000ULL, 0x3,   0x07110206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0},  512, 0, 0, 0, 0, 0, false, false, false },
    /* 10. ARM Official DDK r32p1 Legacy CSF (v10, Mali-G610: nr=42 32B _1_6, nr=48 16B _1_13) */
    { "arm_r32_csf",  true,   1,  6, 0xa8070000ULL, 0x3f,  0x08120206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 1024, 1, 0, 42,  32, 16, false, false, false },
    /* 11. ARM 5th-Gen CSF v12 (Immortalis-G720, r47p0) */
    { "arm_v12_g720", true,   1, 25, 0xc8000000ULL, 0xfff, 0x08130206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 2048, 1, 0, 58, 112, 24, false, false, false },
    /* 12. ARM 5th-Gen CSF v13 (Immortalis-G925, r51p0) */
    { "arm_v13_g925", true,   1, 30, 0xd8000000ULL, 0xfff, 0x08130206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 2048, 1, 0, 58, 112, 24, false, false, false },
    /* 13. ARM 5th-Gen CSF v14 (Mali-G1-Ultra, r52p0: Tiler IR OFF default, MEM_ALLOC_EX 64B) */
    { "arm_v14_g1u",  true,   1, 35, 0xe8000000ULL, 0xfff, 0x08130206ULL, 0x809, 0x1, 0x2830, {0x3fff0000,0,0,0}, 2048, 1, 0, 58, 112, 24, true, false, false },
};

static int g_mock_fds[32];
static int g_mock_fd_count = 0;
static uint64_t g_next_va = 0x100000000ULL;

static const MockProfile *get_profile(void) {
    const char *p = getenv("PARSNIP_MOCK_PROFILE");
    if (!p || !p[0]) return &g_profiles[0];
    for (size_t i = 0; i < sizeof(g_profiles)/sizeof(g_profiles[0]); ++i)
        if (strcmp(g_profiles[i].name, p) == 0) return &g_profiles[i];
    return &g_profiles[0];
}

static bool is_mock_fd(int fd) {
    for (int i = 0; i < g_mock_fd_count; ++i) if (g_mock_fds[i] == fd) return true;
    return false;
}
static void add_mock_fd(int fd) { if (fd >= 0 && g_mock_fd_count < 32) g_mock_fds[g_mock_fd_count++] = fd; }
static void del_mock_fd(int fd) {
    for (int i = 0; i < g_mock_fd_count; ++i)
        if (g_mock_fds[i] == fd) { g_mock_fds[i] = g_mock_fds[--g_mock_fd_count]; return; }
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
    put_prop(buf, &off, 60, 1U, 2); /* RAW_COHERENCY_MODE */
    put_prop(buf, &off, 82, mp->afbc_features, 2);
    put_prop(buf, &off, 84, mp->max_threads, 2);
    put_prop(buf, &off, 85, mp->gpu_features, 3); /* RAW_GPU_FEATURES */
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
    if (is_mock_fd(fd))
        return real_mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return real_mmap(addr, len, prot, flags, fd, off);
}

int ioctl(int fd, int req, ...) {
    init_syms();
    va_list ap; va_start(ap, req); void *arg = va_arg(ap, void *); va_end(ap);
    if (!is_mock_fd(fd)) return real_ioctl(fd, req, arg);

    const MockProfile *mp = get_profile();
    unsigned long ureq = (unsigned long)(uint32_t)req;
    uint32_t type = _IOC_TYPE(ureq);
    uint32_t nr   = _IOC_NR(ureq);
    uint32_t sz   = _IOC_SIZE(ureq);

    if (type != 0x80) { errno = ENOTTY; return -1; }

    switch (nr) {
    case 0: /* KBASE_IOCTL_VERSION_CHECK (JM) */
        if (sz != 4 || mp->is_csf) { errno = ENOTTY; return -1; }
        { struct { uint16_t major, minor; } *v = arg; v->major = mp->ver_maj; v->minor = mp->ver_min; }
        return 0;

    case 52: /* KBASE_IOCTL_VERSION_CHECK_CSF */
        if (sz != 4 || !mp->is_csf) { errno = EPERM; return -1; }
        { struct { uint16_t major, minor; } *v = arg; v->major = mp->ver_maj; v->minor = mp->ver_min; }
        return 0;

    case 1: /* KBASE_IOCTL_SET_FLAGS */
        if (sz != 4) { errno = ENOTTY; return -1; }
        return 0;

    case 3: /* KBASE_IOCTL_GET_GPUPROPS */
        if (getenv("PARSNIP_MOCK_FAIL_GPUPROPS")) { errno = ENOTTY; return -1; }
        if (sz != 16) { errno = ENOTTY; return -1; }
        {
            struct { uint64_t buffer; uint32_t size; uint32_t flags; } *gp = arg;
            uint8_t tmp[512];
            size_t psz = build_gpuprops(mp, tmp);
            if (gp->size == 0 || gp->buffer == 0) return (int)psz;
            memcpy((void *)(uintptr_t)gp->buffer, tmp, gp->size < psz ? gp->size : psz);
        }
        return 0;

    case 5: /* KBASE_IOCTL_MEM_ALLOC */
        if (sz != 32 || mp->force_alloc_ex) { errno = ENOTTY; return -1; }
        {
            uint64_t *m = arg;
            if (m[0] == 0 || (m[3] & 0xF) == 0) { errno = EINVAL; return -1; }
            if (mp->reject_coherent_local && (m[3] & 0x0800ULL)) { errno = EINVAL; return -1; }
            if (mp->reject_exec_init && (m[3] == 0x17ULL)) { errno = EINVAL; return -1; }
            m[1] = __sync_fetch_and_add(&g_next_va, (m[0] + 1) * 4096ULL);
        }
        return 0;

    case 59: /* KBASE_IOCTL_MEM_ALLOC_EX (strict 64B) */
        if (sz != 64) { errno = ENOTTY; return -1; }
        {
            uint64_t *m = arg;
            if (m[0] == 0 || (m[3] & 0xF) == 0) { errno = EINVAL; return -1; }
            uint64_t flags = m[3];
            uint64_t va = __sync_fetch_and_add(&g_next_va, (m[0] + 1) * 4096ULL);
            m[0] = flags; /* out.flags */
            m[1] = va;    /* out.gpu_va */
        }
        return 0;

    case 7:  /* MEM_FREE (8B) */
        if (sz != 8) { errno = ENOTTY; return -1; }
        return 0;
    case 15: /* MEM_SYNC (32B) */
        if (sz != 32) { errno = ENOTTY; return -1; }
        return 0;
    case 38: /* MEM_EXEC_INIT (8B) */
        if (sz != 8 || mp->reject_exec_init) { errno = ENOTTY; return -1; }
        return 0;
    case 2:  /* JOB_SUBMIT (16B) */
        if (sz != 16 || mp->is_csf) { errno = ENOTTY; return -1; }
        return 0;

    case 51: /* CS_GET_GLB_IFACE (strict 24B) */
        if (!mp->is_csf || sz != 24) { errno = ENOTTY; return -1; }
        {
            uint32_t *o = arg;
            o[0] = 0x00010000U; o[1] = 0x1U; o[2] = 1U; o[3] = 0; o[4] = 8U; o[5] = 0;
        }
        return 0;

    case 42: /* CS_QUEUE_GROUP_CREATE_1_6 (strict 32B) */
    case 58: /* CS_QUEUE_GROUP_CREATE (strict 40B or 112B) */
        if (!mp->is_csf || nr != mp->csf_grp_nr || sz != mp->csf_grp_sz) { errno = ENOTTY; return -1; }
        {
            uint8_t *b = arg;
            uint64_t tm, fm, cm;
            memcpy(&tm, b + 0, 8); memcpy(&fm, b + 8, 8); memcpy(&cm, b + 16, 8);
            if (!tm || !fm || !cm || b[24] == 0 || b[26] == 0 || b[27] == 0 || b[28] == 0) {
                errno = EINVAL; return -1;
            }
            int ir = (int)b[29];
            const char *f = getenv("PARSNIP_MOCK_IR_FILE");
            if (f && f[0]) { FILE *fp = fopen(f, "w"); if (fp) { fprintf(fp, "%d\n", ir); fclose(fp); } }
            b[0] = 1; /* out.group_handle */
            uint32_t uid = 1; memcpy(b + 4, &uid, 4);
        }
        return 0;

    case 48: /* CS_TILER_HEAP_INIT (strict 24B or 16B) */
        if (!mp->is_csf || sz != mp->csf_tiler_sz) { errno = ENOTTY; return -1; }
        {
            uint8_t *b = arg;
            uint32_t csz, init_c, max_c; uint16_t tif;
            memcpy(&csz, b + 0, 4); memcpy(&init_c, b + 4, 4);
            memcpy(&max_c, b + 8, 4); memcpy(&tif, b + 12, 2);
            if (!csz || !init_c || !max_c || !tif) { errno = EINVAL; return -1; }
            uint64_t va1 = __sync_fetch_and_add(&g_next_va, 0x200000ULL);
            uint64_t va2 = __sync_fetch_and_add(&g_next_va, 0x200000ULL);
            memcpy(b + 0, &va1, 8); memcpy(b + 8, &va2, 8);
        }
        return 0;

    default:
        errno = ENOTTY;
        return -1;
    }
}
