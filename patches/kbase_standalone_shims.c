/*
 * Standalone shims for PanVK-on-kbase (Android zero-Termux-dependency build).
 * Replaces libdrm.so (forwarding syncobj/panfrost ioctls to pan_kmod_kbase_ioctl)
 * and stubs unused debug-only SPIRV-Tools disassembly helpers in libvtn.a.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* Immutable ELF-spec-compliant .note.parsnip provenance preserved across llvm-strip */
static const struct {
   uint32_t n_namesz;
   uint32_t n_descsz;
   uint32_t n_type;
   char name[8];
   char desc[160];
} g_parsnip_provenance __attribute__((section(".note.parsnip"), used, aligned(4))) = {
   8, 160, 0x50415253U, "PARSNIP",
   "Parsnip Universal Mali Vulkan Driver | v13.0-r15 | Copyright (c) 2026-2027 Ammar Ashraf | License: MIT | Official: https://github.com/playboiammav/Parsnip"
};

#include <drm/drm.h>
#include <xf86drm.h>

extern int pan_kmod_kbase_ioctl(int fd, unsigned long op, void *arg);

#define HIDDEN __attribute__((visibility("hidden")))

HIDDEN int
drmIoctl(int fd, unsigned long request, void *arg)
{
   int ret;
   do {
      ret = ioctl(fd, request, arg);
   } while (ret == -1 && (errno == EINTR || errno == EAGAIN));
   return ret;
}

HIDDEN int
drmGetCap(int fd, uint64_t capability, uint64_t *value)
{
   struct drm_get_cap cap;
   memset(&cap, 0, sizeof(cap));
   cap.capability = capability;
   if (pan_kmod_kbase_ioctl(fd, DRM_IOCTL_GET_CAP, &cap) != 0) {
      if (value) *value = 0;
      return -errno;
   }
   if (value) *value = cap.value;
   return 0;
}

HIDDEN drmVersionPtr
drmGetVersion(int fd)
{
   (void)fd;
   errno = ENOTSUP;
   return NULL;
}

HIDDEN void
drmFreeVersion(drmVersionPtr v)
{
   free(v);
}

HIDDEN int
drmGetDevice2(int fd, uint32_t flags, drmDevicePtr *device)
{
   (void)fd;
   (void)flags;
   if (device) *device = NULL;
   return -ENOTSUP;
}

HIDDEN void
drmFreeDevice(drmDevicePtr *device)
{
   if (device) *device = NULL;
}

HIDDEN int
drmGetDevices2(uint32_t flags, drmDevicePtr devices[], int max_devices)
{
   (void)flags;
   (void)devices;
   (void)max_devices;
   return 0;
}

HIDDEN void
drmFreeDevices(drmDevicePtr devices[], int count)
{
   (void)devices;
   (void)count;
}

HIDDEN int
drmCloseBufferHandle(int fd, uint32_t handle)
{
   struct drm_gem_close args;
   memset(&args, 0, sizeof(args));
   args.handle = handle;
   return pan_kmod_kbase_ioctl(fd, DRM_IOCTL_GEM_CLOSE, &args);
}

HIDDEN int
drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *prime_fd)
{
   struct drm_prime_handle args;
   memset(&args, 0, sizeof(args));
   args.handle = handle;
   args.flags = flags;
   args.fd = -1;
   int ret = pan_kmod_kbase_ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &args);
   if (ret == 0 && prime_fd)
      *prime_fd = args.fd;
   return ret;
}

HIDDEN int
drmPrimeFDToHandle(int fd, int prime_fd, uint32_t *handle)
{
   struct drm_prime_handle args;
   memset(&args, 0, sizeof(args));
   args.fd = prime_fd;
   int ret = pan_kmod_kbase_ioctl(fd, DRM_IOCTL_PRIME_FD_TO_HANDLE, &args);
   if (ret == 0 && handle)
      *handle = args.handle;
   return ret;
}

HIDDEN int
drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle)
{
   struct drm_syncobj_create args;
   memset(&args, 0, sizeof(args));
   args.flags = flags;
   int ret = pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_CREATE, &args);
   if (ret == 0 && handle)
      *handle = args.handle;
   return ret;
}

HIDDEN int
drmSyncobjDestroy(int fd, uint32_t handle)
{
   struct drm_syncobj_destroy args;
   memset(&args, 0, sizeof(args));
   args.handle = handle;
   return pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_DESTROY, &args);
}

HIDDEN int
drmSyncobjHandleToFD(int fd, uint32_t handle, int *obj_fd)
{
   struct drm_syncobj_handle args;
   memset(&args, 0, sizeof(args));
   args.handle = handle;
   args.fd = -1;
   int ret = pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD, &args);
   if (ret == 0 && obj_fd)
      *obj_fd = args.fd;
   return ret;
}

HIDDEN int
drmSyncobjFDToHandle(int fd, int obj_fd, uint32_t *handle)
{
   struct drm_syncobj_handle args;
   memset(&args, 0, sizeof(args));
   args.fd = obj_fd;
   int ret = pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE, &args);
   if (ret == 0 && handle)
      *handle = args.handle;
   return ret;
}

HIDDEN int
drmSyncobjImportSyncFile(int fd, uint32_t handle, int sync_file_fd)
{
   struct drm_syncobj_handle args;
   memset(&args, 0, sizeof(args));
   args.handle = handle;
   args.flags = DRM_SYNCOBJ_FD_TO_HANDLE_FLAGS_IMPORT_SYNC_FILE;
   args.fd = sync_file_fd;
   return pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE, &args);
}

HIDDEN int
drmSyncobjExportSyncFile(int fd, uint32_t handle, int *sync_file_fd)
{
   struct drm_syncobj_handle args;
   memset(&args, 0, sizeof(args));
   args.handle = handle;
   args.flags = DRM_SYNCOBJ_HANDLE_TO_FD_FLAGS_EXPORT_SYNC_FILE;
   args.fd = -1;
   int ret = pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD, &args);
   if (ret == 0 && sync_file_fd)
      *sync_file_fd = args.fd;
   return ret;
}

HIDDEN int
drmSyncobjWait(int fd, uint32_t *handles, unsigned num_handles,
               int64_t timeout_nsec, unsigned flags,
               uint32_t *first_signaled)
{
   struct drm_syncobj_wait args;
   memset(&args, 0, sizeof(args));
   args.handles = (uint64_t)(uintptr_t)handles;
   args.timeout_nsec = timeout_nsec;
   args.count_handles = num_handles;
   args.flags = flags;
   int ret = pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_WAIT, &args);
   if (first_signaled)
      *first_signaled = args.first_signaled;
   return ret;
}

HIDDEN int
drmSyncobjReset(int fd, const uint32_t *handles, uint32_t handle_count)
{
   struct drm_syncobj_array args;
   memset(&args, 0, sizeof(args));
   args.handles = (uint64_t)(uintptr_t)handles;
   args.count_handles = handle_count;
   return pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_RESET, &args);
}

HIDDEN int
drmSyncobjSignal(int fd, const uint32_t *handles, uint32_t handle_count)
{
   struct drm_syncobj_array args;
   memset(&args, 0, sizeof(args));
   args.handles = (uint64_t)(uintptr_t)handles;
   args.count_handles = handle_count;
   return pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_SIGNAL, &args);
}

HIDDEN int
drmSyncobjTimelineSignal(int fd, const uint32_t *handles,
                         uint64_t *points, uint32_t handle_count)
{
   struct drm_syncobj_timeline_array args;
   memset(&args, 0, sizeof(args));
   args.handles = (uint64_t)(uintptr_t)handles;
   args.points = (uint64_t)(uintptr_t)points;
   args.count_handles = handle_count;
   return pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_TIMELINE_SIGNAL, &args);
}

HIDDEN int
drmSyncobjTimelineWait(int fd, uint32_t *handles, uint64_t *points,
                       unsigned num_handles,
                       int64_t timeout_nsec, unsigned flags,
                       uint32_t *first_signaled)
{
   struct drm_syncobj_timeline_wait args;
   memset(&args, 0, sizeof(args));
   args.handles = (uint64_t)(uintptr_t)handles;
   args.points = (uint64_t)(uintptr_t)points;
   args.timeout_nsec = timeout_nsec;
   args.count_handles = num_handles;
   args.flags = flags;
   int ret = pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_TIMELINE_WAIT, &args);
   if (first_signaled)
      *first_signaled = args.first_signaled;
   return ret;
}

HIDDEN int
drmSyncobjQuery2(int fd, uint32_t *handles, uint64_t *points,
                 uint32_t handle_count, uint32_t flags)
{
   struct drm_syncobj_timeline_array args;
   memset(&args, 0, sizeof(args));
   args.handles = (uint64_t)(uintptr_t)handles;
   args.points = (uint64_t)(uintptr_t)points;
   args.count_handles = handle_count;
   args.flags = flags;
   return pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_QUERY, &args);
}

HIDDEN int
drmSyncobjTransfer(int fd,
                   uint32_t dst_handle, uint64_t dst_point,
                   uint32_t src_handle, uint64_t src_point,
                   uint32_t flags)
{
   struct drm_syncobj_transfer args;
   memset(&args, 0, sizeof(args));
   args.src_handle = src_handle;
   args.dst_handle = dst_handle;
   args.src_point = src_point;
   args.dst_point = dst_point;
   args.flags = flags;
   return pan_kmod_kbase_ioctl(fd, DRM_IOCTL_SYNCOBJ_TRANSFER, &args);
}

/* Debug-only SPIRV-Tools disassembly stubs (called only when MESA_SPIRV_PRINT is set) */
HIDDEN void *
spvContextCreate(int env)
{
   (void)env;
   return NULL;
}

HIDDEN int
spvBinaryToText(const void *context, const uint32_t *binary, size_t word_count,
                uint32_t options, void *text, void *diagnostic)
{
   (void)context; (void)binary; (void)word_count;
   (void)options; (void)text; (void)diagnostic;
   return -1;
}

HIDDEN void
spvTextDestroy(void *text)
{
   (void)text;
}

HIDDEN int
spvDiagnosticPrint(const void *diagnostic)
{
   (void)diagnostic;
   return 0;
}

HIDDEN void
spvDiagnosticDestroy(void *diagnostic)
{
   (void)diagnostic;
}

/* Minimal C++ ABI stubs for libpan_v9.cpp.o (compiled with -fno-exceptions / no throws) */
HIDDEN int
__gxx_personality_v0(int version, int actions, uint64_t exceptionClass,
                     void *ue_header, void *context)
{
   (void)version; (void)actions; (void)exceptionClass;
   (void)ue_header; (void)context;
   return 0;
}

HIDDEN void *
__cxa_begin_catch(void *exceptionObject)
{
   return exceptionObject;
}

HIDDEN void
_ZSt9terminatev(void)
{
   abort();
}

/* ==================== Android 10 (API 29) C11 <threads.h> Shims ====================
 * Bionic introduced mtx/cnd/thrd functions at API 30 (@LIBC_R). Wrapping them onto
 * standard pthread@LIBC eliminates ALL @LIBC_R imports so Parsnip loads cleanly
 * on Android 10 (API 29) through Android 17 (API 37). */

HIDDEN int
mtx_init(pthread_mutex_t *mtx, int type)
{
   pthread_mutexattr_t attr;
   pthread_mutexattr_init(&attr);
   if (type & 2) /* mtx_recursive */
      pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
   int r = pthread_mutex_init(mtx, &attr);
   pthread_mutexattr_destroy(&attr);
   return r == 0 ? 0 : 2; /* thrd_success : thrd_error */
}

HIDDEN void
mtx_destroy(pthread_mutex_t *mtx)
{
   pthread_mutex_destroy(mtx);
}

HIDDEN int
mtx_lock(pthread_mutex_t *mtx)
{
   return pthread_mutex_lock(mtx) == 0 ? 0 : 2;
}

HIDDEN int
mtx_unlock(pthread_mutex_t *mtx)
{
   return pthread_mutex_unlock(mtx) == 0 ? 0 : 2;
}

HIDDEN int
cnd_init(pthread_cond_t *cond)
{
   return pthread_cond_init(cond, NULL) == 0 ? 0 : 2;
}

HIDDEN void
cnd_destroy(pthread_cond_t *cond)
{
   pthread_cond_destroy(cond);
}

HIDDEN int
cnd_signal(pthread_cond_t *cond)
{
   return pthread_cond_signal(cond) == 0 ? 0 : 2;
}

HIDDEN int
cnd_broadcast(pthread_cond_t *cond)
{
   return pthread_cond_broadcast(cond) == 0 ? 0 : 2;
}

HIDDEN int
cnd_wait(pthread_cond_t *cond, pthread_mutex_t *mtx)
{
   return pthread_cond_wait(cond, mtx) == 0 ? 0 : 2;
}

struct parsnip_thrd_wrap {
   int (*func)(void *);
   void *arg;
};

static void *
parsnip_thrd_trampoline(void *p)
{
   struct parsnip_thrd_wrap *w = (struct parsnip_thrd_wrap *)p;
   int (*fn)(void *) = w->func;
   void *arg = w->arg;
   free(w);
   return (void *)(intptr_t)fn(arg);
}

HIDDEN int
thrd_create(pthread_t *thr, int (*func)(void *), void *arg)
{
   struct parsnip_thrd_wrap *w = (struct parsnip_thrd_wrap *)malloc(sizeof(*w));
   if (!w) return 3; /* thrd_nomem */
   w->func = func;
   w->arg = arg;
   if (pthread_create(thr, NULL, parsnip_thrd_trampoline, w) != 0) {
      free(w);
      return 2;
   }
   return 0;
}

HIDDEN pthread_t
thrd_current(void)
{
   return pthread_self();
}

HIDDEN int
thrd_join(pthread_t thr, int *res)
{
   void *ret = NULL;
   if (pthread_join(thr, &ret) != 0)
      return 2;
   if (res)
      *res = (int)(intptr_t)ret;
   return 0;
}

HIDDEN void
thrd_yield(void)
{
   sched_yield();
}
