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

struct kbase_ioctl_version_check {
    uint16_t major;
    uint16_t minor;
};

struct kbase_ioctl_set_flags {
    uint32_t create_flags;
};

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

struct kbase_ioctl_mem_free {
    uint64_t gpu_addr;
};

struct kbase_ioctl_job_submit {
    uint64_t addr;
    uint32_t nr_atoms;
    uint32_t stride;
};

static int run_write_value_test(int fd, uint8_t* ptr, uint64_t base_va,
                                uint32_t value_desc, uint8_t atom_num,
                                const char* label) {
    printf("\n=== Test: WRITE_VALUE (%s, value_descriptor=%u) ===\n", label, value_desc);

    uint64_t target_va = base_va + 0x100ULL;
    volatile uint64_t* target_ptr = (volatile uint64_t*)(ptr + 0x100);
    *target_ptr = 0x1122334455667788ULL;
    uint64_t before_val = *target_ptr;

    /* Construct 64-bit WRITE_VALUE Job Descriptor at offset 0x000 */
    memset(ptr, 0, 0x40);
    *(uint32_t*)(ptr + 0x00) = 0;               /* exception_status */
    *(uint8_t*)(ptr + 0x10)  = (2U << 1) | 1U;  /* 0x05: is_64b=1, job_type=2 (WRITE_VALUE) */
    *(uint16_t*)(ptr + 0x12) = 1;               /* job index */
    *(uint64_t*)(ptr + 0x18) = 0;               /* next = 0 */
    *(uint64_t*)(ptr + 0x20) = target_va;       /* payload: target address */
    *(uint32_t*)(ptr + 0x28) = value_desc;      /* payload: value_descriptor */

    __sync_synchronize();

    /* Build 72-byte base_jd_atom */
    uint8_t atom[72];
    memset(atom, 0, sizeof(atom));
    uint64_t jc = base_va;
    uint64_t udata0 = 0xCAFEBABE12345678ULL;
    uint32_t core_req = 0x00000042U; /* BASE_JD_REQ_CS | BASE_JD_REQ_COHERENT_GROUP */
    memcpy(atom + 0x08, &jc, 8);
    memcpy(atom + 0x10, &udata0, 8);
    atom[0x30] = atom_num;
    atom[0x31] = 0; /* prio */
    memcpy(atom + 0x34, &core_req, 4);

    struct kbase_ioctl_job_submit js = {
        .addr = (uint64_t)(uintptr_t)atom,
        .nr_atoms = 1,
        .stride = sizeof(atom),
    };

    int ret = ioctl(fd, (int)KBASE_IOCTL_JOB_SUBMIT, &js);
    printf("  JOB_SUBMIT ret = %d (errno=%d: %s)\n",
           ret, ret < 0 ? errno : 0, ret < 0 ? strerror(errno) : "OK");
    if (ret < 0) return -1;

    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    int pret = poll(&pfd, 1, 2000);
    printf("  poll() ret = %d (revents=0x%x)\n", pret, pfd.revents);
    if (pret <= 0) {
        printf("  ERROR: poll timed out or failed (errno=%d)\n", errno);
        return -1;
    }

    uint8_t ev[64];
    memset(ev, 0, sizeof(ev));
    ssize_t nread = read(fd, ev, sizeof(ev));
    printf("  read() = %zd bytes\n", nread);
    if (nread >= 16) {
        uint32_t event_code = 0;
        uint64_t ret_udata0 = 0;
        memcpy(&event_code, ev + 0x00, 4);
        memcpy(&ret_udata0, ev + 0x08, 8);
        printf("  event_code  = 0x%x (%s) | atom_num=%u | udata[0]=0x%016llx\n",
               event_code,
               event_code == 1 ? "BASE_JD_EVENT_DONE" : "OTHER",
               ev[0x04],
               (unsigned long long)ret_udata0);
    }

    __sync_synchronize();
    uint32_t exc_status = *(volatile uint32_t*)(ptr + 0x00);
    uint64_t after_val = *target_ptr;
    printf("  job.exception_status = 0x%08x (%s)\n",
           exc_status, exc_status == 1 ? "DONE" : "OTHER");
    printf("  target [0x%llx] BEFORE = 0x%016llx\n",
           (unsigned long long)target_va, (unsigned long long)before_val);
    printf("  target [0x%llx] AFTER  = 0x%016llx\n",
           (unsigned long long)target_va, (unsigned long long)after_val);

    return (exc_status == 1 && after_val != before_val) ? 0 : 1;
}

int main(void) {
    int fd = open("/dev/mali0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "open(/dev/mali0) failed: %s\n", strerror(errno));
        return 1;
    }

    struct kbase_ioctl_version_check ver = { .major = 11, .minor = 0 };
    int ret = ioctl(fd, (int)KBASE_IOCTL_VERSION_CHECK, &ver);
    printf("VERSION_CHECK -> ret=%d (kbase %u.%u)\n", ret, ver.major, ver.minor);

    struct kbase_ioctl_set_flags sf = { .create_flags = 0 };
    ret = ioctl(fd, (int)KBASE_IOCTL_SET_FLAGS, &sf);
    printf("SET_FLAGS     -> ret=%d\n", ret);

    /* Map kbase tracking page (BASE_MEM_MAP_TRACKING_HANDLE = 3 << 12) */
    void* track = mmap(NULL, 4096, PROT_NONE, MAP_SHARED, fd, (off_t)(3ULL << 12));
    printf("tracking mmap -> %p (errno=%d)\n", track, track == MAP_FAILED ? errno : 0);

    union kbase_ioctl_mem_alloc ma;
    memset(&ma, 0, sizeof(ma));
    ma.in.va_pages = 1;
    ma.in.commit_pages = 1;
    ma.in.extent = 0;
    ma.in.flags = 0x0000200fULL; /* CPU_RD | CPU_WR | GPU_RD | GPU_WR | SAME_VA */

    ret = ioctl(fd, (int)KBASE_IOCTL_MEM_ALLOC, &ma);
    printf("MEM_ALLOC     -> ret=%d cookie=0x%llx out_flags=0x%llx\n",
           ret, (unsigned long long)ma.out.gpu_va, (unsigned long long)ma.out.flags);
    if (ret < 0) {
        close(fd);
        return 1;
    }

    void* ptr = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)ma.out.gpu_va);
    if (ptr == MAP_FAILED) {
        fprintf(stderr, "mmap(cookie=0x%llx) failed: %s (%d)\n",
                (unsigned long long)ma.out.gpu_va, strerror(errno), errno);
        close(fd);
        return 1;
    }
    uint64_t base_va = (uint64_t)(uintptr_t)ptr;
    printf("SAME_VA mmap  -> base_va=0x%016llx\n", (unsigned long long)base_va);

    int t1 = run_write_value_test(fd, (uint8_t*)ptr, base_va, 1, 1, "SYSTEM_TIMESTAMP");
    if (t1 == 0) {
        run_write_value_test(fd, (uint8_t*)ptr, base_va, 3, 2, "ZERO");
    }

    munmap(ptr, 4096);
    struct kbase_ioctl_mem_free mf = { .gpu_addr = base_va };
    ret = ioctl(fd, (int)KBASE_IOCTL_MEM_FREE, &mf);
    printf("\nMEM_FREE(0x%016llx) -> ret=%d\n", (unsigned long long)base_va, ret);

    if (track != MAP_FAILED) munmap(track, 4096);
    close(fd);
    return t1 == 0 ? 0 : 1;
}
