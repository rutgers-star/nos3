#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "cfe.h"
#include "cfe_es_msgids.h"
#include "mgr_msgids.h"
#include "mk3_progress.h"

#define PROBE_PIPE_DEPTH 8
#define PROBE_INTERVAL_MS 2000
#define PROBE_REPLY_MS 500
#define PROBE_POLL_MS 20

static const CFE_SB_MsgId_Atom_t RequestMid[MK3_PROGRESS_SOURCE_COUNT] = {CFE_ES_SEND_HK_MID, MGR_REQ_HK_MID};
static const CFE_SB_MsgId_Atom_t ReplyMid[MK3_PROGRESS_SOURCE_COUNT] = {CFE_ES_HK_TLM_MID, MGR_HK_TLM_MID};

static int64_t MK3_ProgressMonotonicMs(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    {
        return -1;
    }
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static bool MK3_ProgressDrain(CFE_SB_PipeId_t pipe)
{
    CFE_SB_Buffer_t *packet;
    for (unsigned int drained = 0; drained <= PROBE_PIPE_DEPTH; ++drained)
    {
        CFE_Status_t status = CFE_SB_ReceiveBuffer(&packet, pipe, CFE_SB_POLL);
        if (status != CFE_SUCCESS)
        {
            return status == CFE_SB_NO_MESSAGE;
        }
    }
    return false;
}

static bool MK3_ProgressRequest(void *context, MK3_ProgressSource source, uint16_t *sequence)
{
    CFE_SB_PipeId_t pipe = *(CFE_SB_PipeId_t *)context;
    CFE_MSG_CommandHeader_t command;
    CFE_SB_Buffer_t *packet;
    CFE_SB_MsgId_t reply = CFE_SB_ValueToMsgId(ReplyMid[source]);
    int64_t started = MK3_ProgressMonotonicMs();

    if (started < 0 || !MK3_ProgressDrain(pipe) ||
        CFE_MSG_Init(CFE_MSG_PTR(command), CFE_SB_ValueToMsgId(RequestMid[source]), sizeof(command)) != CFE_SUCCESS ||
        CFE_MSG_SetFcnCode(CFE_MSG_PTR(command), 0) != CFE_SUCCESS ||
        CFE_SB_TransmitMsg(CFE_MSG_PTR(command), true) != CFE_SUCCESS)
    {
        return false;
    }

    for (int64_t now = MK3_ProgressMonotonicMs(); now >= started && now - started < PROBE_REPLY_MS;
         now = MK3_ProgressMonotonicMs())
    {
        CFE_Status_t status = CFE_SB_ReceiveBuffer(&packet, pipe, CFE_SB_POLL);
        if (status == CFE_SB_NO_MESSAGE)
        {
            OS_TaskDelay(PROBE_POLL_MS);
            continue;
        }
        if (status != CFE_SUCCESS)
        {
            return false;
        }

        CFE_SB_MsgId_t mid;
        if (CFE_MSG_GetMsgId(&packet->Msg, &mid) == CFE_SUCCESS && CFE_SB_MsgId_Equal(mid, reply))
        {
            return CFE_MSG_GetSequenceCount(&packet->Msg, sequence) == CFE_SUCCESS;
        }
    }

    return false;
}

void MK3_ProgressMain(void)
{
    const char *path = getenv("MK3_PROGRESS_SOCKET");
    struct sockaddr_un destination = {.sun_family = AF_UNIX};
    CFE_SB_PipeId_t pipe;
    uint32 runStatus = CFE_ES_RunStatus_APP_RUN;
    MK3_ProgressState state = {0};

    if (path == NULL || path[0] != '/' || strlen(path) >= sizeof(destination.sun_path))
    {
        CFE_ES_WriteToSysLog("MK3_PROGRESS: disabled (set MK3_PROGRESS_SOCKET to an absolute socket path)\n");
        CFE_ES_ExitApp(CFE_ES_RunStatus_APP_EXIT);
        return;
    }

    strcpy(destination.sun_path, path);
    int socketFd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (socketFd < 0 || CFE_SB_CreatePipe(&pipe, PROBE_PIPE_DEPTH, "MK3_PROGRESS_PIPE") != CFE_SUCCESS ||
        CFE_SB_Subscribe(CFE_SB_ValueToMsgId(ReplyMid[MK3_PROGRESS_ES]), pipe) != CFE_SUCCESS ||
        CFE_SB_Subscribe(CFE_SB_ValueToMsgId(ReplyMid[MK3_PROGRESS_MGR]), pipe) != CFE_SUCCESS)
    {
        if (socketFd >= 0)
        {
            close(socketFd);
        }
        CFE_ES_WriteToSysLog("MK3_PROGRESS: socket or Software Bus initialization failed\n");
        CFE_ES_ExitApp(CFE_ES_RunStatus_APP_ERROR);
        return;
    }

    while (CFE_ES_RunLoop(&runStatus))
    {
        if (MK3_ProgressCycle(&state, MK3_ProgressRequest, &pipe))
        {
            int64_t now = MK3_ProgressMonotonicMs();
            if (now >= 0)
            {
                char report[80];
                int length = snprintf(report, sizeof(report), "mk3-progress-v1 %" PRId64 " %u %u\n", now,
                                      (unsigned int)state.Sequence[MK3_PROGRESS_ES],
                                      (unsigned int)state.Sequence[MK3_PROGRESS_MGR]);
                sendto(socketFd, report, (size_t)length, MSG_DONTWAIT, (struct sockaddr *)&destination,
                       sizeof(destination));
            }
        }
        OS_TaskDelay(PROBE_INTERVAL_MS);
    }

    close(socketFd);
    CFE_ES_ExitApp(runStatus);
}
