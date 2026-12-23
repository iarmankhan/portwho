#include <stdint.h>
#include <stddef.h>

#ifdef __APPLE__
#include <libproc.h>
#include <string.h>

// The SDK owns the vnode layout. Only copy a complete, absolute cwd.
uint64_t portwho_cwd(uint64_t pid, uint8_t *out, size_t capacity) {
    if (!pid || pid > INT32_MAX) return 0;
    struct proc_vnodepathinfo paths = {0};
    int n = proc_pidinfo((int)pid, PROC_PIDVNODEPATHINFO, 0, &paths, sizeof paths);
    if (n != sizeof paths) return 0;
    const char *path = paths.pvi_cdir.vip_path;
    size_t len = strnlen(path, sizeof paths.pvi_cdir.vip_path);
    if (path[0] != '/' || len == sizeof paths.pvi_cdir.vip_path || len > capacity) return 0;
    memcpy(out, path, len);
    return len;
}
#else
// Linux uses procfs directly from Blood.
uint64_t portwho_cwd(uint64_t pid, uint8_t *out, size_t capacity) {
    (void)pid; (void)out; (void)capacity;
    return 0;
}
#endif
