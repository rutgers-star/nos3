#include "mk3_progress.h"

#include <assert.h>
#include <stdio.h>

typedef struct
{
    bool Reply[MK3_PROGRESS_SOURCE_COUNT];
    uint16_t Sequence[MK3_PROGRESS_SOURCE_COUNT];
    unsigned int Attempts[MK3_PROGRESS_SOURCE_COUNT];
} TestBus;

static bool Exchange(void *context, MK3_ProgressSource source, uint16_t *sequence)
{
    TestBus *bus = context;
    ++bus->Attempts[source];
    *sequence = bus->Sequence[source];
    return bus->Reply[source];
}

int main(void)
{
    MK3_ProgressState state = {0};
    TestBus bus = {.Reply = {true, true}, .Sequence = {0x3FFF, 42}};

    assert(MK3_ProgressCycle(&state, Exchange, &bus));
    assert(!MK3_ProgressCycle(&state, Exchange, &bus)); /* repeated ES HK */
    assert(bus.Attempts[MK3_PROGRESS_MGR] == 1);

    bus.Sequence[MK3_PROGRESS_ES] = 0;
    assert(!MK3_ProgressCycle(&state, Exchange, &bus)); /* ES wrapped, MGR repeated */
    assert(state.Sequence[MK3_PROGRESS_ES] == 0);
    bus.Sequence[MK3_PROGRESS_ES] = 1;
    bus.Sequence[MK3_PROGRESS_MGR] = 41;
    assert(!MK3_ProgressCycle(&state, Exchange, &bus)); /* old MGR HK */
    assert(state.Sequence[MK3_PROGRESS_MGR] == 42);

    bus.Sequence[MK3_PROGRESS_ES] = 2;
    bus.Reply[MK3_PROGRESS_MGR] = false;
    assert(!MK3_ProgressCycle(&state, Exchange, &bus)); /* ES alone */
    bus.Reply[MK3_PROGRESS_ES] = false;
    bus.Reply[MK3_PROGRESS_MGR] = true;
    bus.Sequence[MK3_PROGRESS_MGR] = 43;
    assert(!MK3_ProgressCycle(&state, Exchange, &bus)); /* MGR alone */
    bus.Reply[MK3_PROGRESS_ES] = true;
    bus.Sequence[MK3_PROGRESS_ES] = 0x4000;
    assert(!MK3_ProgressCycle(&state, Exchange, &bus)); /* invalid sequence width */

    bus.Sequence[MK3_PROGRESS_ES] = 3;
    assert(MK3_ProgressCycle(&state, Exchange, &bus));
    assert(state.Sequence[MK3_PROGRESS_ES] == 3 && state.Sequence[MK3_PROGRESS_MGR] == 43);
    puts("MK3 progress gate passed");
    return 0;
}
