#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/watchdog.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define WATCHDOG_CLASS "/sys/class/watchdog/watchdog0"
#define WATCHDOG_OF_LINK WATCHDOG_CLASS "/device/of_node"
#define WATCHDOG_NODE "/sys/firmware/devicetree/base/amba/watchdog@f8005000"
#define WATCHDOG_DEV "/dev/watchdog0"
#define WATCHDOG_PARAM "/sys/module/cadence_wdt/parameters/"
#define RUN_DIR "/run/spicesat-watchdog"
#define REPORT_PREFIX "mk3-progress-v1 "
#define REPORT_MAX_AGE_MS 1000
#define EXPIRY_MARGIN_MS 1000
#define SEQUENCE_MASK 0x3FFFu
#define SEQUENCE_HALF 0x2000u

struct ProgressReport
{
    int64_t timestamp;
    unsigned es;
    unsigned mgr;
};

static int64_t MonotonicMs(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    {
        return -1;
    }
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static bool ReadDecimal(const char **input, char delimiter, uint64_t limit, uint64_t *number)
{
    const char *start = *input;
    char *end;
    unsigned long long value;

    if (*start < '0' || *start > '9')
    {
        return false;
    }
    errno = 0;
    value = strtoull(start, &end, 10);
    if (errno != 0 || value > limit || *end != delimiter)
    {
        return false;
    }
    *input = end + 1;
    *number = (uint64_t)value;
    return true;
}

static bool ParseReport(const char *data, struct ProgressReport *report)
{
    const char *input = data + sizeof(REPORT_PREFIX) - 1;
    uint64_t timestamp;
    uint64_t es;
    uint64_t mgr;

    if (strncmp(data, REPORT_PREFIX, sizeof(REPORT_PREFIX) - 1) != 0 ||
        !ReadDecimal(&input, ' ', INT64_MAX, &timestamp) || !ReadDecimal(&input, ' ', SEQUENCE_MASK, &es) ||
        !ReadDecimal(&input, '\n', SEQUENCE_MASK, &mgr) || *input != '\0')
    {
        return false;
    }
    *report = (struct ProgressReport){.timestamp = (int64_t)timestamp, .es = (unsigned)es, .mgr = (unsigned)mgr};
    return true;
}

static bool SequenceAdvanced(unsigned old, unsigned latest)
{
    unsigned delta = (latest - old) & SEQUENCE_MASK;

    return delta != 0 && delta < SEQUENCE_HALF;
}

static bool FreshReport(const struct ProgressReport *report, const struct ProgressReport *last, int64_t started,
                        int64_t deadline, int64_t now)
{
    return now >= 0 && now < deadline && report->timestamp >= started && report->timestamp <= now &&
           now - report->timestamp <= REPORT_MAX_AGE_MS &&
           (last->timestamp < 0 || (report->timestamp > last->timestamp && SequenceAdvanced(last->es, report->es) &&
                                    SequenceAdvanced(last->mgr, report->mgr)));
}

static bool ReceiveReport(int fd, pid_t child, struct ProgressReport *report)
{
    char buf[80];
    union
    {
        struct cmsghdr alignment;
        char bytes[CMSG_SPACE(sizeof(struct ucred))];
    } control;
    struct iovec iov = {.iov_base = buf, .iov_len = sizeof(buf) - 1};
    struct msghdr message = {.msg_iov = &iov,
                             .msg_iovlen = 1,
                             .msg_control = control.bytes,
                             .msg_controllen = sizeof(control.bytes)};
    ssize_t length = recvmsg(fd, &message, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    struct cmsghdr *cmsg;
    struct ucred peer;

    if (length <= 0 || (message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) != 0 || memchr(buf, '\0', (size_t)length) != NULL)
    {
        return false;
    }

    cmsg = CMSG_FIRSTHDR(&message);
    if (cmsg == NULL || cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_CREDENTIALS ||
        cmsg->cmsg_len != CMSG_LEN(sizeof(peer)))
    {
        return false;
    }
    memcpy(&peer, CMSG_DATA(cmsg), sizeof(peer));
    if (peer.pid != child || peer.uid != getuid() || peer.gid != getgid())
    {
        return false;
    }

    buf[length] = '\0';
    return ParseReport(buf, report);
}

static int ApprovedTimeout(const char *path)
{
    const char *prefix = "timeout_sec=";
    char version[40];
    char timeout_line[40];
    const char *input = timeout_line + strlen(prefix);
    struct stat status;
    uint64_t timeout;
    int result = -1;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);

    if (fd < 0)
    {
        return -1;
    }
    if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_uid != 0 || (status.st_mode & 077) != 0)
    {
        close(fd);
        return -1;
    }

    FILE *approval = fdopen(fd, "r");
    if (approval == NULL)
    {
        close(fd);
        return -1;
    }
    if (fgets(version, sizeof(version), approval) && strcmp(version, "mk3-cadence-reset-v1\n") == 0 &&
        fgets(timeout_line, sizeof(timeout_line), approval) && strncmp(timeout_line, prefix, strlen(prefix)) == 0 &&
        ReadDecimal(&input, '\n', 516, &timeout) && *input == '\0' && timeout >= 5 && fgetc(approval) == EOF &&
        !ferror(approval))
    {
        result = (int)timeout;
    }
    fclose(approval);
    return result;
}

static bool ReadExact(const char *path, void *bytes, size_t size)
{
    FILE *property = fopen(path, "rb");
    if (property == NULL)
    {
        return false;
    }
    bool valid = fread(bytes, 1, size, property) == size && fgetc(property) == EOF && !ferror(property);
    fclose(property);
    return valid;
}

static bool ReadUnsigned(const char *path, uint64_t *number)
{
    char buf[32];
    const char *input = buf;
    FILE *param = fopen(path, "r");
    if (param == NULL)
    {
        return false;
    }
    bool valid = fgets(buf, sizeof(buf), param) && ReadDecimal(&input, '\n', UINT_MAX, number) && *input == '\0' &&
                 fgetc(param) == EOF && !ferror(param);
    fclose(param);
    return valid;
}

static bool Preflight(int timeout, dev_t *expected_device)
{
    const char compatible[] = "cdns,wdt-r1p2";
    char actual_compatible[sizeof(compatible)];
    char resolved[PATH_MAX];
    unsigned char timeout_property[4];
    uint64_t nowayout;
    uint64_t module_timeout;
    struct stat status;
    unsigned device_major;
    unsigned device_minor;

    if (realpath(WATCHDOG_CLASS "/device/driver", resolved) == NULL ||
        strcmp(resolved, "/sys/bus/platform/drivers/cdns-wdt") != 0 ||
        realpath(WATCHDOG_OF_LINK, resolved) == NULL || strcmp(resolved, WATCHDOG_NODE) != 0 ||
        !ReadExact(WATCHDOG_NODE "/compatible", actual_compatible, sizeof(actual_compatible)) ||
        memcmp(compatible, actual_compatible, sizeof(compatible)) != 0 ||
        lstat(WATCHDOG_NODE "/reset-on-timeout", &status) != 0 || !S_ISREG(status.st_mode) || status.st_size != 0)
    {
        fprintf(stderr, "MK3 watchdog: required Cadence reset-mode device tree and driver are absent\n");
        return false;
    }
    if (!ReadExact(WATCHDOG_NODE "/timeout-sec", timeout_property, sizeof(timeout_property)) ||
        !ReadUnsigned(WATCHDOG_PARAM "wdt_timeout", &module_timeout) || module_timeout != 0 ||
        !ReadUnsigned(WATCHDOG_PARAM "nowayout", &nowayout) || nowayout != 0)
    {
        fprintf(stderr, "MK3 watchdog: require an explicit DT timeout, default module timeout and nowayout=0\n");
        return false;
    }
    uint32_t dt_timeout = ((uint32_t)timeout_property[0] << 24) | ((uint32_t)timeout_property[1] << 16) |
                          ((uint32_t)timeout_property[2] << 8) | timeout_property[3];
    if (dt_timeout != (uint32_t)timeout)
    {
        fprintf(stderr, "MK3 watchdog: DT timeout differs from approved timeout\n");
        return false;
    }

    FILE *device = fopen(WATCHDOG_CLASS "/dev", "r");
    int fields = device == NULL ? 0 : fscanf(device, "%u:%u", &device_major, &device_minor);
    if (device != NULL)
    {
        fclose(device);
    }
    if (fields != 2 || lstat(WATCHDOG_DEV, &status) != 0 || !S_ISCHR(status.st_mode) ||
        status.st_rdev != makedev(device_major, device_minor))
    {
        fprintf(stderr, "MK3 watchdog: character device does not match the live watchdog class\n");
        return false;
    }
    *expected_device = status.st_rdev;
    return true;
}

static int ArmWatchdog(dev_t expected_device)
{
    char node_path[64];
    struct stat status;
    int watchdog = -1;
    int node = open(WATCHDOG_DEV, O_PATH | O_CLOEXEC | O_NOFOLLOW);

    if (node >= 0)
    {
        if (fstat(node, &status) == 0 && S_ISCHR(status.st_mode) && status.st_rdev == expected_device)
        {
            /* O_PATH pins the verified node without invoking the driver. This open arms it. */
            snprintf(node_path, sizeof(node_path), "/proc/self/fd/%d", node);
            watchdog = open(node_path, O_WRONLY | O_CLOEXEC);
        }
        else
        {
            errno = ENODEV;
        }
        int saved_errno = errno;
        close(node);
        errno = saved_errno;
    }
    return watchdog;
}

static int OpenReceiver(char directory[], char path[], size_t path_size)
{
    const int enabled = 1;
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    struct stat status;

    if (lstat(RUN_DIR, &status) != 0 || !S_ISDIR(status.st_mode) || status.st_uid != 0 || (status.st_mode & 077) != 0 ||
        mkdtemp(directory) == NULL)
    {
        directory[0] = '\0';
        return -1;
    }
    int length = snprintf(path, path_size, "%s/report.sock", directory);
    if (length < 0 || (size_t)length >= path_size || (size_t)length >= sizeof(address.sun_path))
    {
        return -1;
    }
    memcpy(address.sun_path, path, (size_t)length + 1);
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd >= 0 && (setsockopt(fd, SOL_SOCKET, SO_PASSCRED, &enabled, sizeof(enabled)) != 0 ||
                    bind(fd, (const struct sockaddr *)&address, sizeof(address)) != 0))
    {
        close(fd);
        fd = -1;
    }
    return fd;
}

static bool ChildRunning(pid_t *child)
{
    if (*child > 0 && waitpid(*child, NULL, WNOHANG) == 0)
    {
        return true;
    }
    *child = -1;
    return false;
}

static void StopChild(pid_t child)
{
    if (ChildRunning(&child))
    {
        int64_t started = MonotonicMs();
        kill(child, SIGTERM);
        for (int64_t now = MonotonicMs(); now >= started && started >= 0 && now - started < 2000;
             now = MonotonicMs())
        {
            if (poll(NULL, 0, 50) >= 0 && !ChildRunning(&child))
            {
                return;
            }
        }
        if (ChildRunning(&child))
        {
            kill(child, SIGKILL);
        }
    }
}

static bool Disarm(int watchdog)
{
    int option = WDIOS_DISABLECARD;

    if (ioctl(watchdog, WDIOC_SETOPTIONS, &option) != 0)
    {
        perror("MK3 watchdog: disable refused, preserving descriptor and expiry");
        return false;
    }
    fprintf(stderr, "MK3 watchdog: deliberate maintenance disarm accepted\n");
    return true;
}

static void Supervise(int watchdog, int listener, int signals, pid_t child, int64_t started, int timeout,
                      bool valid_start)
{
    struct pollfd inputs[2] = {{signals, POLLIN, 0}, {listener, POLLIN, 0}};
    struct ProgressReport last = {.timestamp = -1};
    int64_t deadline = started + (int64_t)timeout * 1000 - EXPIRY_MARGIN_MS;
    bool feeding = valid_start;

    for (;;)
    {
        int64_t now = MonotonicMs();
        if (feeding && (now < 0 || now >= deadline || !ChildRunning(&child)))
        {
            fprintf(stderr, "MK3 watchdog: lost cFS progress at monotonic_ms=%" PRId64 "; preserving expiry\n", now);
            feeding = false;
        }

        /* On failure, only the deliberate maintenance signal can disarm. Keep the open watchdog descriptor. */
        int ready = poll(inputs, feeding ? 2 : 1, feeding ? (int)(deadline - now) : -1);
        if (ready < 0)
        {
            if (errno != EINTR)
            {
                perror("MK3 watchdog: poll failed, preserving expiry");
                feeding = false;
                poll(NULL, 0, 100);
            }
            continue;
        }
        if ((inputs[0].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 ||
            (feeding && (inputs[1].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0))
        {
            fprintf(stderr, "MK3 watchdog: notification channel failed; preserving expiry\n");
            feeding = false;
            poll(NULL, 0, 100);
        }

        if ((inputs[0].revents & POLLIN) != 0)
        {
            struct signalfd_siginfo signal_info;
            if (read(signals, &signal_info, sizeof(signal_info)) == (ssize_t)sizeof(signal_info))
            {
                if (signal_info.ssi_signo == SIGUSR1 && Disarm(watchdog))
                {
                    return;
                }
                if (signal_info.ssi_signo != SIGCHLD)
                {
                    fprintf(stderr, "MK3 watchdog: supervisor signal %u; withholding keepalives\n", signal_info.ssi_signo);
                    feeding = false;
                }
            }
            if (!ChildRunning(&child))
            {
                fprintf(stderr, "MK3 watchdog: cFS exited; preserving expiry\n");
                feeding = false;
            }
        }

        struct ProgressReport report;
        if (feeding && (inputs[1].revents & POLLIN) != 0 && ReceiveReport(listener, child, &report))
        {
            now = MonotonicMs();
            if (FreshReport(&report, &last, started, deadline, now) && ChildRunning(&child))
            {
                if (ioctl(watchdog, WDIOC_KEEPALIVE, NULL) != 0)
                {
                    perror("MK3 watchdog: keepalive failed, preserving expiry");
                    feeding = false;
                    continue;
                }
                last = report;
                deadline = now + (int64_t)timeout * 1000 - EXPIRY_MARGIN_MS;
                fprintf(stderr, "MK3 watchdog: keepalive monotonic_ms=%" PRId64 " progress_ms=%" PRId64
                                " es=%u mgr=%u\n",
                        now, report.timestamp, report.es, report.mgr);
            }
        }
    }
}

int main(int argc, char **argv)
{
    char runtime_directory[] = RUN_DIR "/progress.XXXXXX";
    char socket_path[sizeof(((struct sockaddr_un *)0)->sun_path)] = {0};
    struct watchdog_info info;
    struct stat status;
    int launch[2];
    dev_t expected_device;
    int timeout;
    int accepted_timeout;
    sigset_t watch_signals;
    sigset_t inherited;
    char go;

    if (argc != 3 || (strcmp(argv[1], "--check") != 0 && strcmp(argv[1], "--arm") != 0) ||
        argv[2][0] != '/' || getuid() != 0 || geteuid() != 0)
    {
        fprintf(stderr, "usage as root: %s {--check|--arm} /path/to/watchdog.approved\n", argv[0]);
        return 2;
    }
    timeout = ApprovedTimeout(argv[2]);
    if (timeout < 0)
    {
        fprintf(stderr, "MK3 watchdog: missing or invalid operator-verified approval file\n");
        return 2;
    }
    if (!Preflight(timeout, &expected_device))
    {
        return 2;
    }
    if (strcmp(argv[1], "--check") == 0)
    {
        fprintf(stderr, "MK3 watchdog: reset-mode preflight passed; approved timeout setting=%d s\n", timeout);
        return 0;
    }
    if (stat("./core-cpu1", &status) != 0 || !S_ISREG(status.st_mode) || access("./core-cpu1", X_OK) != 0 ||
        access("./cf/mk3_progress.so", R_OK) != 0)
    {
        fprintf(stderr, "MK3 watchdog: expected core-cpu1 and the progress module in the cpu1 working directory\n");
        return 2;
    }

    sigemptyset(&watch_signals);
    sigaddset(&watch_signals, SIGCHLD);
    sigaddset(&watch_signals, SIGUSR1);
    sigaddset(&watch_signals, SIGTERM);
    sigaddset(&watch_signals, SIGINT);
    sigaddset(&watch_signals, SIGHUP);
    if (sigprocmask(SIG_BLOCK, &watch_signals, &inherited) != 0)
    {
        perror("MK3 watchdog: could not block supervisor signals");
        return 2;
    }
    int signals = signalfd(-1, &watch_signals, SFD_NONBLOCK | SFD_CLOEXEC);
    int listener = OpenReceiver(runtime_directory, socket_path, sizeof(socket_path));
    int result = 2;
    if (signals < 0 || listener < 0 || setenv("MK3_PROGRESS_SOCKET", socket_path, 1) != 0 ||
        socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, launch) != 0)
    {
        perror("MK3 watchdog: could not prepare supervisor");
        goto cleanup;
    }

    /* Fork before opening the watchdog, so the flight child can never inherit its armed descriptor. */
    pid_t child = fork();
    if (child == 0)
    {
        close(signals);
        close(listener);
        close(launch[0]);
        if (read(launch[1], &go, sizeof(go)) == sizeof(go) && go == '1')
        {
            close(launch[1]);
            sigprocmask(SIG_SETMASK, &inherited, NULL);
            execl("./core-cpu1", "core-cpu1", "-R", "PO", (char *)NULL);
            perror("MK3 watchdog: could not exec core-cpu1");
        }
        _exit(127);
    }
    close(launch[1]);
    int64_t started = MonotonicMs();
    if (child < 0 || started < 0)
    {
        close(launch[0]);
        StopChild(child);
        fprintf(stderr, "MK3 watchdog: child or monotonic clock unavailable\n");
        goto cleanup;
    }

    /* Opening this node arms the counter. Every later fault keeps it open and withholds keepalives. */
    int watchdog = ArmWatchdog(expected_device);
    if (watchdog < 0)
    {
        close(launch[0]);
        StopChild(child);
        perror("MK3 watchdog: could not acquire watchdog0");
        goto cleanup;
    }
    bool verified = ioctl(watchdog, WDIOC_GETSUPPORT, &info) == 0 &&
                    (info.options & (WDIOF_KEEPALIVEPING | WDIOF_MAGICCLOSE)) == (WDIOF_KEEPALIVEPING | WDIOF_MAGICCLOSE) &&
                    ioctl(watchdog, WDIOC_GETTIMEOUT, &accepted_timeout) == 0 && accepted_timeout == timeout;
    if (verified)
    {
        verified = send(launch[0], "1", 1, MSG_NOSIGNAL) == 1;
    }
    close(launch[0]);

    if (verified)
    {
        fprintf(stderr, "MK3 watchdog: armed monotonic_ms=%" PRId64 " accepted_timeout_s=%d cfs_pid=%ld\n", started,
                accepted_timeout, (long)child);
    }
    else
    {
        fprintf(stderr, "MK3 watchdog: validation failed after arming; preserving expiry\n");
    }
    Supervise(watchdog, listener, signals, child, started, timeout, verified);

    /* Supervise only returns after the driver accepted explicit disarm. */
    close(watchdog);
    StopChild(child);
    result = 0;

cleanup:
    if (listener >= 0)
    {
        close(listener);
    }
    if (signals >= 0)
    {
        close(signals);
    }
    if (socket_path[0] != '\0')
    {
        unlink(socket_path);
    }
    if (runtime_directory[0] != '\0')
    {
        rmdir(runtime_directory);
    }
    return result;
}
