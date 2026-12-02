#define main SupervisorMain
#include "mk3-flight-supervisor.c"
#undef main

#include <assert.h>

static void TestReports(void)
{
    struct ProgressReport first = {.timestamp = -1};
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

    assert(FreshReport(&last, &first, 999, 5000, 2000));
    assert(!FreshReport(&last, &first, 1001, 5000, 1500));
    assert(!FreshReport(&last, &first, 999, 5000, 999));
    assert(!FreshReport(&last, &first, 999, 5000, 2001));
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

int main(void)
{
    TestReports();
    TestPeerCredentials();
    puts("MK3 watchdog supervisor progress checks passed");
    return 0;
}
