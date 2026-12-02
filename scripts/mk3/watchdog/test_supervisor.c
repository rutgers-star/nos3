#define main SupervisorMain
#include "mk3-flight-supervisor.c"
#undef main

#include <assert.h>

static void TestReports(void)
{
    struct ProgressReport last;
    struct ProgressReport next;

    assert(ParseReport("mk3-progress-v1 1000 16383 6\n", &last));
    assert(last.timestamp == 1000 && last.es == 16383 && last.mgr == 6);
    assert(!ParseReport("mk3-progress-v1 1000 16384 6\n", &next));
    assert(!ParseReport("mk3-progress-v1 1000 1 -1\n", &next));
    assert(!ParseReport("mk3-progress-v1 9223372036854775808 1 6\n", &next));
    assert(!ParseReport("mk3-progress-v1 1000 1 6\ntrailing", &next));
    assert(!ParseReport("mk3-progress-v1 1000 1 6", &next));
    assert(!ParseReport("mk3-progress-v9 1000 1 6\n", &next));

    assert(FreshReport(&last, NULL, 999, 5000, 2000));
    assert(!FreshReport(&last, NULL, 1001, 5000, 1500));
    assert(!FreshReport(&last, NULL, 999, 5000, 999));
    assert(!FreshReport(&last, NULL, 999, 5000, 2001));
    assert(!FreshReport(&last, &last, 999, 5000, 1500));

    assert(ParseReport("mk3-progress-v1 3200 0 7\n", &next));
    assert(FreshReport(&next, &last, 999, 5000, 3250));
    assert(!FreshReport(&next, &last, 999, 3250, 3250));
    assert(!FreshReport(&next, &last, 999, 3249, 3250));
    next.mgr = last.mgr;
    assert(!FreshReport(&next, &last, 999, 5000, 3250));
    next.mgr = last.mgr - 1;
    assert(!FreshReport(&next, &last, 999, 5000, 3250));
}

static void TestPeerCredentials(void)
{
    const char sample[] = "mk3-progress-v1 1000 1 2\n";
    char oversized[128];
    const int enabled = 1;
    int pair[2];
    int status;
    struct ProgressReport report;

    assert(socketpair(AF_UNIX, SOCK_DGRAM, 0, pair) == 0);
    assert(setsockopt(pair[0], SOL_SOCKET, SO_PASSCRED, &enabled, sizeof(enabled)) == 0);
    assert(!ReceiveReport(pair[0], getpid(), &report));
    memset(oversized, '0', sizeof(oversized));
    assert(send(pair[1], oversized, sizeof(oversized), 0) == (ssize_t)sizeof(oversized));
    assert(!ReceiveReport(pair[0], getpid(), &report));
    assert(send(pair[1], "\0", 1, 0) == 1);
    assert(!ReceiveReport(pair[0], getpid(), &report));
    assert(send(pair[1], sample, sizeof(sample) - 1, 0) == (ssize_t)sizeof(sample) - 1);

    pid_t child = fork();
    assert(child >= 0);
    if (child == 0)
    {
        ssize_t length = send(pair[1], sample, sizeof(sample) - 1, 0);
        _exit(length == (ssize_t)sizeof(sample) - 1 ? 0 : 1);
    }
    assert(!ReceiveReport(pair[0], child, &report));
    struct pollfd receiver = {.fd = pair[0], .events = POLLIN};
    assert(poll(&receiver, 1, 1000) == 1);
    assert(ReceiveReport(pair[0], child, &report));
    assert(report.es == 1 && report.mgr == 2);
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    close(pair[0]);
    close(pair[1]);
}

static void TestStartupWindow(void)
{
    const int enabled = 1;
    const int64_t old_window_ms = 9000;
    int pair[2];
    sigset_t watch_signals;
    sigset_t previous_mask;
    struct ProgressReport first;

    sigemptyset(&watch_signals);
    sigaddset(&watch_signals, SIGCHLD);
    sigaddset(&watch_signals, SIGUSR1);
    assert(sigprocmask(SIG_BLOCK, &watch_signals, &previous_mask) == 0);
    int signals = signalfd(-1, &watch_signals, SFD_NONBLOCK | SFD_CLOEXEC);
    assert(signals >= 0);
    assert(socketpair(AF_UNIX, SOCK_DGRAM, 0, pair) == 0);
    assert(setsockopt(pair[0], SOL_SOCKET, SO_PASSCRED, &enabled, sizeof(enabled)) == 0);

    /* Advance the simulated startup epoch beyond the old 9 s window without a real sleep. */
    int64_t now = MonotonicMs();
    assert(now >= 0);
    int64_t started = now - 11000;
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0)
    {
        char report[80];
        int length = snprintf(report, sizeof(report), "mk3-progress-v1 %" PRId64 " 1 2\n", MonotonicMs());
        close(pair[0]);
        if (length <= 0 || send(pair[1], report, (size_t)length, 0) != length)
        {
            _exit(1);
        }
        pause();
        _exit(2);
    }
    close(pair[1]);
    assert(WaitForStartupProgress(pair[0], signals, &child, started, started + old_window_ms, &first) ==
           STARTUP_FAILED);
    assert(WaitForStartupProgress(pair[0], signals, &child, started, started + STARTUP_PROGRESS_TIMEOUT_MS, &first) ==
           STARTUP_READY);
    assert(first.es == 1 && first.mgr == 2);

    int64_t armed_at = first.timestamp + 2;
    struct ProgressReport queued_before_arming = {.timestamp = armed_at - 1, .es = 2, .mgr = 3};
    struct ProgressReport next = {.timestamp = armed_at + 1, .es = 3, .mgr = 4};
    assert(!FreshReport(&first, &first, armed_at, armed_at + old_window_ms, armed_at));
    assert(!FreshReport(&queued_before_arming, &first, armed_at, armed_at + old_window_ms, armed_at));
    assert(FreshReport(&next, &first, armed_at, armed_at + old_window_ms, armed_at + 1));

    now = MonotonicMs();
    assert(WaitForStartupProgress(pair[0], signals, &child, now, now + 20, &first) == STARTUP_FAILED);
    assert(ChildRunning(&child));
    assert(kill(getpid(), SIGUSR1) == 0);
    now = MonotonicMs();
    assert(WaitForStartupProgress(pair[0], signals, &child, now, now + 1000, &first) == STARTUP_CANCELLED);
    StopChild(child);
    close(pair[0]);
    close(signals);
    assert(sigprocmask(SIG_SETMASK, &previous_mask, NULL) == 0);
}

int main(void)
{
    TestReports();
    TestPeerCredentials();
    TestStartupWindow();
    puts("MK3 watchdog supervisor progress checks passed");
    return 0;
}
