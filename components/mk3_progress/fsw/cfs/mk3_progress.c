#include "mk3_progress.h"

#define CCSDS_SEQUENCE_MASK 0x3FFFu
#define CCSDS_SEQUENCE_HALF 0x2000u

bool MK3_ProgressCycle(MK3_ProgressState *state, MK3_ProgressExchange exchange, void *context)
{
    for (MK3_ProgressSource source = MK3_PROGRESS_ES; source < MK3_PROGRESS_SOURCE_COUNT; ++source)
    {
        uint16_t sequence;
        if (!exchange(context, source, &sequence) || sequence > CCSDS_SEQUENCE_MASK)
        {
            return false;
        }

        unsigned int advance = ((unsigned int)sequence - state->Sequence[source]) & CCSDS_SEQUENCE_MASK;
        if (state->Seen[source] && (advance == 0 || advance >= CCSDS_SEQUENCE_HALF))
        {
            return false;
        }
        state->Sequence[source] = sequence;
        state->Seen[source] = true;
    }

    return true;
}
