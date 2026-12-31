/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Ammar Ashraf (playboiammav)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define KBASE_IOCTL_VERSION_CHECK 0xc0048000U
#define KBASE_IOCTL_SET_FLAGS     0x40048001U
#define KBASE_IOCTL_JOB_SUBMIT    0x40108002U
#define KBASE_IOCTL_MEM_ALLOC     0xc0208005U
#define KBASE_IOCTL_MEM_FREE      0x40088007U
#define KBASE_IOCTL_MEM_EXEC_INIT 0x40088026U

#define SNAP_DIR "/data/local/tmp/mali_re/compute_snapshot"

struct kbase_ioctl_version_check { uint16_t major; uint16_t minor; };
struct kbase_ioctl_set_flags     { uint32_t create_flags; };
struct kbase_ioctl_mem_exec_init { uint64_t va_pages; };
struct kbase_ioctl_mem_free      { uint64_t gpu_addr; };
struct kbase_ioctl_job_submit    { uint64_t addr; uint32_t nr_atoms; uint32_t stride; };

union kbase_ioctl_mem_alloc {
    struct { uint64_t va_pages, commit_pages, extent, flags; } in;
    struct { uint64_t flags, gpu_va; } out;
};

static int load_bin(const char* name, void* dst, size_t len) {
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", SNAP_DIR, name);
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "Failed to open %s: %s\n", path, strerror(errno));
        return -1;
    }
    size_t n = fread(dst, 1, len, f);
    fclose(f);
    return (n == len) ? 0 : -1;
}

int main(void) {
    int fd = open("/dev/mali0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "open(/dev/mali0) failed: %s\n", strerror(errno));
        return 1;
    }

    struct kbase_ioctl_version_check ver = { 11, 0 };
    if (ioctl(fd, (int)KBASE_IOCTL_VERSION_CHECK, &ver) < 0) { perror("VERSION_CHECK"); return 1; }
    struct kbase_ioctl_set_flags sf = { 0 };
    if (ioctl(fd, (int)KBASE_IOCTL_SET_FLAGS, &sf) < 0) { perror("SET_FLAGS"); return 1; }
    void* track = mmap(NULL, 4096, PROT_NONE, MAP_SHARED, fd, (off_t)(3ULL << 12));

    struct kbase_ioctl_mem_exec_init exec_init = { .va_pages = 16384 };
    int eret = ioctl(fd, (int)KBASE_IOCTL_MEM_EXEC_INIT, &exec_init);
    printf("kbase %u.%u initialized (tracking=%p, MEM_EXEC_INIT=%d)\n",
           ver.major, ver.minor, track, eret);

    /* 1. Allocate executable GPU page (flags=0x17: CPU_RD|CPU_WR|GPU_RD|GPU_EX) */
    union kbase_ioctl_mem_alloc ma_sh;
    memset(&ma_sh, 0, sizeof(ma_sh));
    ma_sh.in.va_pages = 1;
    ma_sh.in.commit_pages = 1;
    ma_sh.in.flags = 0x00000017ULL;
    if (ioctl(fd, (int)KBASE_IOCTL_MEM_ALLOC, &ma_sh) < 0) { perror("MEM_ALLOC shader"); return 1; }
    uint64_t shader_gpu_va = ma_sh.out.gpu_va;
    uint8_t* shader_cpu = (uint8_t*)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)shader_gpu_va);
    if (shader_cpu == MAP_FAILED) { perror("mmap shader"); return 1; }
    if (shader_gpu_va == 0x41000ULL) {
        shader_gpu_va = (uint64_t)(uintptr_t)shader_cpu;
    }
    memset(shader_cpu, 0, 4096);
    if (load_bin("shader.bin", shader_cpu, 512) < 0) return 1;
    printf("Shader page: gpu_va=0x%016llx (cpu=%p, loaded 512B Valhall ISA)\n",
           (unsigned long long)shader_gpu_va, (void*)shader_cpu);

    /* 2. Allocate SAME_VA descriptor page (flags=0x200f) */
    union kbase_ioctl_mem_alloc ma_desc;
    memset(&ma_desc, 0, sizeof(ma_desc));
    ma_desc.in.va_pages = 1;
    ma_desc.in.commit_pages = 1;
    ma_desc.in.flags = 0x0000200fULL;
    if (ioctl(fd, (int)KBASE_IOCTL_MEM_ALLOC, &ma_desc) < 0) { perror("MEM_ALLOC desc"); return 1; }
    uint8_t* desc = (uint8_t*)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)ma_desc.out.gpu_va);
    if (desc == MAP_FAILED) { perror("mmap desc"); return 1; }
    uint64_t desc_va = (uint64_t)(uintptr_t)desc;
    memset(desc, 0, 4096);

    /* 3. Allocate SAME_VA 4 KB output data buffer (flags=0x200f), init 64 floats to 1.0f */
    union kbase_ioctl_mem_alloc ma_data;
    memset(&ma_data, 0, sizeof(ma_data));
    ma_data.in.va_pages = 1;
    ma_data.in.commit_pages = 1;
    ma_data.in.flags = 0x0000200fULL;
    if (ioctl(fd, (int)KBASE_IOCTL_MEM_ALLOC, &ma_data) < 0) { perror("MEM_ALLOC data"); return 1; }
    float* data = (float*)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)ma_data.out.gpu_va);
    if (data == MAP_FAILED) { perror("mmap data"); return 1; }
    uint64_t data_va = (uint64_t)(uintptr_t)data;
    for (int i = 0; i < 64; ++i) data[i] = 1.0f;

    printf("Desc page:   va=0x%016llx\n", (unsigned long long)desc_va);
    printf("Data page:   va=0x%016llx (64 floats = 1.0f)\n", (unsigned long long)data_va);

    /* Layout inside desc page (preserving exact alignments!):
     * +0x000: Job[0] (COMPUTE, 128 bytes)
     * +0x100: SPD (64 bytes)
     * +0x180: TLS (64 bytes)
     * +0x200: FAU (64 bytes)
     * +0x280: Buffer Descriptor (64 bytes)
     * +0x300: Resource Table base (64B aligned); original pointer was base|8 (+0x308)
     */
    uint8_t* job_p      = desc + 0x000;
    uint8_t* spd_p      = desc + 0x100;
    uint8_t* tls_p      = desc + 0x180;
    uint8_t* fau_p      = desc + 0x200;
    uint8_t* bd_p       = desc + 0x280;
    uint8_t* res_base_p = desc + 0x300;

    uint64_t job_va      = desc_va + 0x000;
    uint64_t spd_va      = desc_va + 0x100;
    uint64_t tls_va      = desc_va + 0x180;
    uint64_t fau_va      = desc_va + 0x200;
    uint64_t bd_va       = desc_va + 0x280;
    uint64_t res_va_tag  = (desc_va + 0x300) | 8ULL; /* base | entry_count(8) */

    if (load_bin("job1.bin", job_p, 128) < 0) return 1;
    if (load_bin("spd.bin", spd_p, 64) < 0) return 1;
    if (load_bin("tls.bin", tls_p, 64) < 0) return 1;
    if (load_bin("fau.bin", fau_p, 64) < 0) return 1;
    if (load_bin("buf_desc.bin", bd_p, 64) < 0) return 1;
    /* res_table.bin was captured at original base+8, so load at res_base_p+8 */
    if (load_bin("res_table.bin", res_base_p, 128) < 0) return 1;

    /* Patch SPD -> our executable shader VA */
    memcpy(spd_p + 0x08, &shader_gpu_va, 8);

    /* Patch Buffer Descriptor -> 4096 bytes & our data_va */
    uint32_t buf_size = 4096;
    memcpy(bd_p + 0x04, &buf_size, 4);
    memcpy(bd_p + 0x08, &data_va, 8);

    /* Patch Resource Table entry at res_base+0x40 (res_table.bin+0x38) -> (1ULL << 56) | bd_va */
    uint64_t res_entry = (1ULL << 56) | (bd_va & 0x0000FFFFFFFFFFFFULL);
    uint64_t res0_entry = (1ULL << 56) | (bd_va & 0x0000FFFFFFFFFFFFULL);
    uint64_t res0_size = 0x20ULL;
    memcpy(res_base_p + 0x00, &res0_entry, 8);
    memcpy(res_base_p + 0x08, &res0_size, 8);
    memcpy(res_base_p + 0x40, &res_entry, 8);

    /* Patch FAU: slot 0 (+0x00) = data_va (64-bit storage buffer base ptr!), slot 1 (+0x08) = FMA constants */
    memcpy(fau_p + 0x00, &data_va, 8);
    memset(fau_p + 0x10, 0, 48);

    /* Patch COMPUTE Job descriptor */
    uint32_t zero32 = 0, one32 = 1;
    uint16_t idx1 = 1, dep0 = 0;
    uint64_t zero64 = 0;
    memcpy(job_p + 0x00, &zero32, 4);
    memcpy(job_p + 0x12, &idx1, 2);
    memcpy(job_p + 0x14, &dep0, 2);
    memcpy(job_p + 0x18, &zero64, 8);
    memcpy(job_p + 0x28, &one32, 4); /* groups_x = 1 */
    memcpy(job_p + 0x2c, &one32, 4); /* groups_y = 1 */
    memcpy(job_p + 0x30, &one32, 4); /* groups_z = 1 */
    memcpy(job_p + 0x60, &res_va_tag, 8);
    memcpy(job_p + 0x68, &spd_va, 8);
    memcpy(job_p + 0x70, &tls_va, 8);
    memcpy(job_p + 0x78, &fau_va, 8);

    printf("\nBEFORE GPU execution: data[0..3] = %.6f, %.6f, %.6f, %.6f\n",
           data[0], data[1], data[2], data[3]);

    __sync_synchronize();

    uint8_t atom[72];
    memset(atom, 0, sizeof(atom));
    uint64_t udata0 = 0xDEADBEEF12345678ULL;
    uint32_t core_req = 0x0000004eU;
    memcpy(atom + 0x08, &job_va, 8);
    memcpy(atom + 0x10, &udata0, 8);
    atom[0x30] = 1;
    atom[0x31] = 0;
    memcpy(atom + 0x34, &core_req, 4);

    struct kbase_ioctl_job_submit js = {
        .addr = (uint64_t)(uintptr_t)atom,
        .nr_atoms = 1,
        .stride = sizeof(atom),
    };
    int ret = ioctl(fd, (int)KBASE_IOCTL_JOB_SUBMIT, &js);
    printf("JOB_SUBMIT ret = %d (errno=%d: %s)\n",
           ret, ret < 0 ? errno : 0, ret < 0 ? strerror(errno) : "OK");
    if (ret < 0) return 1;

    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    int pret = poll(&pfd, 1, 2000);
    if (pret <= 0) {
        fprintf(stderr, "poll failed/timeout (pret=%d, errno=%d)\n", pret, errno);
        return 1;
    }

    uint8_t ev[64];
    memset(ev, 0, sizeof(ev));
    ssize_t nread = read(fd, ev, sizeof(ev));
    uint32_t event_code = 0;
    memcpy(&event_code, ev, 4);

    __sync_synchronize();
    uint32_t exc_status = *(volatile uint32_t*)(job_p + 0x00);

    printf("read() = %zd bytes | event_code = 0x%x (%s)\n",
           nread, event_code, event_code == 1 ? "BASE_JD_EVENT_DONE" : "FAULT/OTHER");
    printf("job.exception_status = 0x%08x (%s)\n",
           exc_status, exc_status == 1 ? "DONE" : "FAULT/OTHER");
    float d0 = data[0];
    printf("AFTER  GPU execution: data[0..3] = %.6f, %.6f, %.6f, %.6f\n",
           data[0], data[1], data[2], data[3]);
    fflush(stdout);

    munmap(data, 4096);
    munmap(desc, 4096);
    munmap(shader_cpu, 4096);
    if (ma_sh.out.gpu_va != 0x41000ULL) {
        struct kbase_ioctl_mem_free mf = { .gpu_addr = shader_gpu_va };
        ioctl(fd, (int)KBASE_IOCTL_MEM_FREE, &mf);
    }
    if (track != MAP_FAILED) munmap(track, 4096);
    close(fd);
    return (event_code == 1 && exc_status == 1 && d0 > 1.002f && d0 < 1.003f) ? 0 : 2;
}
