#ifndef MK3_PROGRESS_H
#define MK3_PROGRESS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    MK3_PROGRESS_ES,
    MK3_PROGRESS_MGR,
    MK3_PROGRESS_SOURCE_COUNT
} MK3_ProgressSource;

typedef struct
{
    uint16_t Sequence[MK3_PROGRESS_SOURCE_COUNT];
    bool Seen[MK3_PROGRESS_SOURCE_COUNT];
} MK3_ProgressState;

typedef bool (*MK3_ProgressExchange)(void *context, MK3_ProgressSource source, uint16_t *sequence);

bool MK3_ProgressCycle(MK3_ProgressState *state, MK3_ProgressExchange exchange, void *context);

#endif
