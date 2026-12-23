#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifdef __APPLE__
#include <libproc.h>
#else
#include <sys/syscall.h>
#endif

struct process {
    pid_t parent;
    uint64_t start;
};

#ifdef __APPLE__
static int inspect(pid_t pid, struct process *p, int check_owner) {
    struct proc_bsdinfo info = {0};
    if (proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &info, sizeof info) != sizeof info)
        return 0;
    uid_t uid = getuid();
    if (check_owner && (info.pbi_uid != uid || info.pbi_ruid != uid ||
                        info.pbi_svuid != uid || (info.pbi_flags & PROC_FLAG_SYSTEM)))
        return 0;
    p->parent = info.pbi_ppid;
    p->start = info.pbi_start_tvsec * 1000000ULL + info.pbi_start_tvusec;
    return p->start != 0;
}

static uint64_t elapsed(uint64_t start) {
    time_t now = time(NULL);
    return now > 0 && (uint64_t)now > start / 1000000 ? now - start / 1000000 : 0;
}
#else
static int owned(pid_t pid) {
    char path[64], line[256];
    snprintf(path, sizeof path, "/proc/%d/status", pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    unsigned real, effective, saved, fs;
    int ok = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "Uid: %u %u %u %u", &real, &effective, &saved, &fs) == 4) {
            uid_t uid = getuid();
            ok = real == uid && effective == uid && saved == uid && fs == uid;
            break;
        }
    }
    fclose(f);
    return ok;
}

static int inspect(pid_t pid, struct process *p, int check_owner) {
    char path[64], buf[4096];
    snprintf(path, sizeof path, "/proc/%d/stat", pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    // comm can itself contain a closing parenthesis, spaces and newlines.
    char *end = strrchr(buf, ')');
    if (!end || end[1] != ' ' || !end[2] || end[3] != ' ') return 0;
    char *field = end + 4;
    for (int i = 4; i <= 22; i++) {
        errno = 0;
        unsigned long long value = strtoull(field, &end, 10);
        if (errno || end == field || *end != ' ') return 0;
        if (i == 4) p->parent = (pid_t)value;
        if (i == 22) p->start = value;
        field = end + 1;
    }
    return p->start != 0 && (!check_owner || owned(pid));
}

static uint64_t elapsed(uint64_t start) {
    struct timespec now;
    long hz = sysconf(_SC_CLK_TCK);
    if (hz <= 0 || clock_gettime(CLOCK_BOOTTIME, &now)) return 0;
    uint64_t seconds = start / hz;
    return (uint64_t)now.tv_sec > seconds ? now.tv_sec - seconds : 0;
}
#endif

uint64_t pw_age(uint64_t pid) {
    struct process p;
    if (!pid || pid > INT32_MAX || !inspect((pid_t)pid, &p, 0)) return 0;
    return elapsed(p.start);
}

uint64_t pw_identity(uint64_t pid) {
    if (pid <= 1 || pid > INT32_MAX || getuid() == 0 || getuid() != geteuid()) return 0;
    struct process p;
    pid_t ancestor = getpid();
    for (int depth = 0; ancestor > 1; depth++) {
        if (depth >= 256 || ancestor == (pid_t)pid || !inspect(ancestor, &p, 0))
            return 0;
        ancestor = p.parent;
    }
    return inspect((pid_t)pid, &p, 1) ? p.start : 0;
}

uint64_t pw_stop(uint64_t pid, uint64_t identity, uint64_t force) {
    if (!identity || pid <= 1 || pid > INT32_MAX || force > 1) return 0;
    int sig = force ? SIGKILL : SIGTERM;
#ifdef __APPLE__
    // Darwin has no pidfd. Minimize the gap between the last check and kill.
    return pw_identity(pid) == identity && kill((pid_t)pid, sig) == 0;
#elif defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
    int fd = syscall(SYS_pidfd_open, (pid_t)pid, 0);
    if (fd < 0) return 0;
    int ok = pw_identity(pid) == identity &&
             syscall(SYS_pidfd_send_signal, fd, sig, NULL, 0) == 0;
    close(fd);
    return ok;
#else
    (void)sig;
    return 0;
#endif
}

// Keep both sockets open for the duration of the probe. No port is reserved
// after return. A dual-stack host must accept both wildcard binds.
uint64_t pw_available(uint64_t port) {
    if (!port || port > 65535) return 2;
    struct sockaddr_in v4 = { .sin_family = AF_INET, .sin_port = htons(port) };
    struct sockaddr_in6 v6 = { .sin6_family = AF_INET6, .sin6_port = htons(port) };
    int fd[2] = {-1, -1};
    int result = 2;
    for (int i = 0; i < 2; i++) {
        fd[i] = socket(i ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
        if (fd[i] < 0) {
            if (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT) continue;
            result = 2;
            break;
        }
        int one = 1;
        if (i && setsockopt(fd[i], IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof one)) {
            result = 2;
            break;
        }
        struct sockaddr *addr = i ? (struct sockaddr *)&v6 : (struct sockaddr *)&v4;
        if (bind(fd[i], addr, i ? sizeof v6 : sizeof v4)) {
            if (errno == EADDRNOTAVAIL) continue;
            result = (errno == EADDRINUSE || errno == EACCES) ? 0 : 2;
            break;
        }
        result = 1;
    }
    for (int i = 0; i < 2; i++) if (fd[i] >= 0) close(fd[i]);
    return result;
}

uint64_t pw_pause(uint64_t ms) {
    struct timespec wait = { .tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000 };
    while (nanosleep(&wait, &wait) && errno == EINTR) {}
    return 0;
}
