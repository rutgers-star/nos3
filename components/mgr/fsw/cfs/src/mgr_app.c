/*******************************************************************************
** File: mgr_app.c
**
** Purpose:
**   This file contains the source code for the MGR application.
**
*******************************************************************************/

/*
** Include Files
*/
#include <arpa/inet.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "mgr_app.h"

#define MGR_NOS3_CHECKOUT_WINDOW_MS 5000u
#define MGR_EXPERIMENT_LIMIT_MS 500000u
#define MGR_EXPERIMENT_POLL_MS  20u
#define MGR_SAVED_PLANNED_SAFE_REBOOT 0xA5u

/*
** Global Data
*/
MGR_AppData_t MGR_AppData;

static bool MGR_IsSafeMode(uint8 mode)
{
    return mode == MGR_SAFE_MODE || mode == MGR_SAFE_REBOOT_MODE;
}

static void MGR_RecordModeCommandError(void)
{
    /* Length validation tentatively counted this command as accepted. */
    MGR_AppData.HkTelemetryPkt.CommandCount--;
    MGR_AppData.HkTelemetryPkt.CommandErrorCount++;
}

static void MGR_PublishHousekeeping(void)
{
    CFE_MSG_Message_t *hk     = CFE_MSG_PTR(MGR_AppData.HkTelemetryPkt.TlmHeader);
    CFE_MSG_Message_t *config = CFE_MSG_PTR(MGR_AppData.ModeConfig.TlmHeader);

    CFE_SB_TimeStampMsg(hk);
    CFE_SB_TransmitMsg(hk, true);
    CFE_SB_TimeStampMsg(config);
    CFE_SB_TransmitMsg(config, true);
}

static void MGR_ReportModeDispatchFailure(void)
{
    if (MGR_AppData.ModeConfig.Failed != 0)
    {
        CFE_EVS_SendEvent(MGR_MODE_DISPATCH_ERR_EID, CFE_EVS_EventType_ERROR,
                          "MGR: Mode [%u] output dispatch failed, mask=0x%08lX",
                          (unsigned int)MGR_AppData.ModeConfig.SpacecraftMode,
                          (unsigned long)MGR_AppData.ModeConfig.Failed);
    }
}

static void MGR_AcknowledgeWatchdogProgress(const CFE_MSG_Message_t *message)
{
    const MGR_WatchdogReq_cmd_t *request = (const MGR_WatchdogReq_cmd_t *)message;
    MGR_WatchdogAck_tlm_t        reply;
    CFE_MSG_Size_t              size = 0;
    CFE_MSG_FcnCode_t           code = 0;
    bool                        valid = false;

    /* The MGR command loop reaches this point only after completing mode work. */
    if (MGR_AppData.ModeConfig.SpacecraftMode < MGR_SAFE_MODE ||
        MGR_AppData.ModeConfig.SpacecraftMode > MGR_IDLE_MODE ||
        MGR_AppData.ModeConfig.SpacecraftMode != MGR_AppData.HkTelemetryPkt.SpacecraftMode ||
        MGR_AppData.ModeConfig.Failed != 0 || CFE_MSG_GetSize(message, &size) != CFE_SUCCESS ||
        size != sizeof(*request) || CFE_MSG_GetFcnCode(message, &code) != CFE_SUCCESS || code != 0 ||
        CFE_MSG_ValidateChecksum(message, &valid) != CFE_SUCCESS || !valid)
    {
        return;
    }

    /* Health polling must not publish housekeeping or write the retained state. */
    if (CFE_MSG_Init(CFE_MSG_PTR(reply.TlmHeader), CFE_SB_ValueToMsgId(MGR_WATCHDOG_ACK_MID), sizeof(reply)) ==
        CFE_SUCCESS)
    {
        reply.Challenge = request->Challenge;
        CFE_SB_TransmitMsg(CFE_MSG_PTR(reply.TlmHeader), true);
    }
}

static bool MGR_TransitionMode(uint8 mode)
{
    uint8 previous_mode = MGR_AppData.HkTelemetryPkt.SpacecraftMode;

    if (mode == previous_mode)
    {
        return true;
    }

    MGR_ApplyModeOutputs(mode);
    MGR_ReportModeDispatchFailure();
    if (mode == MGR_SCIENCE_MODE && MGR_AppData.ModeConfig.Failed != 0)
    {
        /* Restore the previous requests before any consumer can see Experiment permission. */
        MGR_ApplyModeOutputs(previous_mode);
        MGR_ReportModeDispatchFailure();
        return false;
    }

    MGR_AppData.HkTelemetryPkt.SpacecraftMode = mode;
    MGR_AppData.PlannedSafeReboot = false;
    MGR_AppData.CheckoutExpiresMs = 0;
    if (mode != MGR_SCIENCE_MODE)
    {
        MGR_AppData.ExperimentDeadlineMs = 0;
    }
    MGR_PublishHousekeeping();
    MGR_SaveHkFile();
    return true;
}

static uint64 MGR_MonotonicMs(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    {
        return UINT64_MAX;
    }
    return (uint64)now.tv_sec * 1000u + (uint64)now.tv_nsec / 1000000u;
}

static void MGR_EndExperiment(const char *reason)
{
    MGR_TransitionMode(MGR_IDLE_MODE);
    CFE_EVS_SendEvent(MGR_EXPERIMENT_EXIT_INF_EID, CFE_EVS_EventType_INFORMATION,
                      "MGR: Experiment ended (%s); mode IDLE", reason);
}

void MGR_CheckExperimentDeadline(uint64 now_ms)
{
    if (MGR_AppData.HkTelemetryPkt.SpacecraftMode == MGR_SCIENCE_MODE &&
        MGR_AppData.ExperimentDeadlineMs != 0 && now_ms >= MGR_AppData.ExperimentDeadlineMs)
    {
        MGR_EndExperiment(now_ms == UINT64_MAX ? "clock unavailable" : "time limit reached");
    }
}

static void MGR_DelayExperimentPoll(uint64 now_ms)
{
    const uint64 deadline_ms = MGR_AppData.ExperimentDeadlineMs;
    if (deadline_ms > now_ms)
    {
        const uint64 next_poll_ms = now_ms + MGR_EXPERIMENT_POLL_MS;
        const uint64 wake_ms = deadline_ms < next_poll_ms ? deadline_ms : next_poll_ms;
        const struct timespec wake_at = {
            .tv_sec = (time_t)(wake_ms / 1000u),
            .tv_nsec = (long)(wake_ms % 1000u) * 1000000L,
        };

        /* Keep this delay independent of both the wall clock and NOS3 simulation time. */
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &wake_at, NULL);
    }
}

#if MGR_CFG_NOS3_MODE_OUTPUTS
static bool MGR_StartSimulatedExperiment(void)
{
    const uint64 now_ms = MGR_MonotonicMs();
    const uint64 checkout_expiry = MGR_AppData.CheckoutExpiresMs;

    /* Each run needs a fresh simulator checkout. Consume it even on a failed request. */
    MGR_AppData.CheckoutExpiresMs = 0;
    if (MGR_AppData.HkTelemetryPkt.SpacecraftMode != MGR_IDLE_MODE || MGR_AppData.Detumbling ||
        now_ms >= checkout_expiry)
    {
        return false;
    }

    MGR_AppData.ExperimentDeadlineMs = now_ms + MGR_EXPERIMENT_LIMIT_MS;
    if (!MGR_TransitionMode(MGR_SCIENCE_MODE))
    {
        MGR_AppData.ExperimentDeadlineMs = 0;
        return false;
    }
    return true;
}

static bool MGR_SetSimulatedDetumble(bool active)
{
    MGR_AppData.Detumbling = active;
    MGR_AppData.CheckoutExpiresMs = 0;
    if (active && MGR_AppData.HkTelemetryPkt.SpacecraftMode == MGR_SCIENCE_MODE)
    {
        MGR_EndExperiment("ADCS detumble");
        return true;
    }

    /* Detumble changes the ADCS configuration without releasing a Safe latch. */
    MGR_ApplyModeOutputs(MGR_AppData.HkTelemetryPkt.SpacecraftMode);
    MGR_ReportModeDispatchFailure();
    if (!active && MGR_AppData.ModeConfig.Failed != 0)
    {
        /* Keep the restrictive overlay if the simulator rejected recovery dispatch. */
        MGR_AppData.Detumbling = true;
        MGR_ApplyModeOutputs(MGR_AppData.HkTelemetryPkt.SpacecraftMode);
        MGR_ReportModeDispatchFailure();
        MGR_PublishHousekeeping();
        return false;
    }
    MGR_PublishHousekeeping();
    return true;
}

static bool MGR_ApplySimulatedTransition(uint8 event)
{
    const uint8 mode = MGR_AppData.HkTelemetryPkt.SpacecraftMode;
    switch (event)
    {
        case MGR_TEST_CHECKOUT_READY:
        {
            const uint64 now_ms = MGR_MonotonicMs();
            if (mode != MGR_IDLE_MODE || MGR_AppData.Detumbling || now_ms == UINT64_MAX)
            {
                return false;
            }
            MGR_AppData.CheckoutExpiresMs = now_ms + MGR_NOS3_CHECKOUT_WINDOW_MS;
            return true;
        }
        case MGR_TEST_EXPERIMENT_COMPLETE:
            if (mode != MGR_SCIENCE_MODE)
            {
                return false;
            }
            MGR_EndExperiment("simulated completion");
            return true;
        case MGR_TEST_DETUMBLE_BEGIN:
        case MGR_TEST_DETUMBLE_COMPLETE:
        {
            const bool active = event == MGR_TEST_DETUMBLE_BEGIN;
            if (MGR_AppData.Detumbling == active)
            {
                return false;
            }
            return MGR_SetSimulatedDetumble(active);
        }
        default:
            return false;
    }
}
#endif

/*
** Application entry point and main process loop
*/
void MGR_AppMain(void)
{
    int32 status = OS_SUCCESS;

    /*
    ** Create the first Performance Log entry
    */
    CFE_ES_PerfLogEntry(MGR_PERF_ID);

    /*
    ** Perform application initialization
    */
    status = MGR_AppInit();
    if (status != CFE_SUCCESS)
    {
        MGR_AppData.RunStatus = CFE_ES_RunStatus_APP_ERROR;
    }
    else
    {
        /* Allow consumers to subscribe before the initial configuration and housekeeping are sent. */
        CFE_ES_WaitForStartupSync(10000);
        MGR_ApplyModeOutputs(MGR_AppData.HkTelemetryPkt.SpacecraftMode);
        MGR_ReportModeDispatchFailure();
        MGR_PublishHousekeeping();
    }

    /*
    ** Main loop
    */
    while (CFE_ES_RunLoop(&MGR_AppData.RunStatus) == true)
    {
        /*
        ** Performance log exit stamp
        */
        CFE_ES_PerfLogExit(MGR_PERF_ID);

        /* A timed SB wait uses wall time in NOS3 OSAL. Poll while an Experiment has a deadline. */
        const bool timed_experiment = MGR_AppData.ExperimentDeadlineMs != 0;
        status = CFE_SB_ReceiveBuffer((CFE_SB_Buffer_t **)&MGR_AppData.MsgPtr, MGR_AppData.CmdPipe,
                                     timed_experiment ? CFE_SB_POLL : CFE_SB_PEND_FOREVER);
        if (timed_experiment)
        {
            const uint64 now_ms = MGR_MonotonicMs();
            MGR_CheckExperimentDeadline(now_ms);
            if (status == CFE_SB_NO_MESSAGE)
            {
                MGR_DelayExperimentPoll(now_ms);
            }
        }

        /*
        ** Begin performance metrics on anything after this line. This will help to determine
        ** where we are spending most of the time during this app execution.
        */
        CFE_ES_PerfLogEntry(MGR_PERF_ID);

        /*
        ** If the CFE_SB_ReceiveBuffer was successful, then continue to process the command packet
        ** If not, then exit the application in error.
        ** Note that a SB read error should not always result in an app quitting.
        */
        if (status == CFE_SUCCESS)
        {
            MGR_ProcessCommandPacket();
        }
        else if (status != CFE_SB_NO_MESSAGE || !timed_experiment)
        {
            CFE_EVS_SendEvent(MGR_PIPE_ERR_EID, CFE_EVS_EventType_ERROR, "MGR: SB Pipe Read Error = %d", (int)status);
            MGR_AppData.RunStatus = CFE_ES_RunStatus_APP_ERROR;
        }
    }

    /*
    ** Performance log exit stamp
    */
    CFE_ES_PerfLogExit(MGR_PERF_ID);

    /*
    ** Exit the application
    */
    CFE_ES_ExitApp(MGR_AppData.RunStatus);
}

/*
** Initialize application
*/
int32 MGR_AppInit(void)
{
    int32 status = OS_SUCCESS;

    MGR_AppData.RunStatus = CFE_ES_RunStatus_APP_RUN;
    MGR_AppData.Detumbling = false;
    MGR_AppData.CheckoutExpiresMs = 0;
    MGR_AppData.ExperimentDeadlineMs = 0;

    /*
    ** Register the events
    */
    status = CFE_EVS_Register(NULL, 0, CFE_EVS_EventFilter_BINARY); /* as default, no filters are used */
    if (status != CFE_SUCCESS)
    {
        CFE_ES_WriteToSysLog("MGR: Error registering for event services: 0x%08X\n", (unsigned int)status);
        return status;
    }

    /*
    ** Create the Software Bus command pipe
    */
    status = CFE_SB_CreatePipe(&MGR_AppData.CmdPipe, MGR_PIPE_DEPTH, "MGR_CMD_PIPE");
    if (status != CFE_SUCCESS)
    {
        CFE_EVS_SendEvent(MGR_PIPE_ERR_EID, CFE_EVS_EventType_ERROR, "Error Creating SB Pipe,RC=0x%08X",
                          (unsigned int)status);
        return status;
    }

    /*
    ** Subscribe to ground commands
    */
    status = CFE_SB_Subscribe(CFE_SB_ValueToMsgId(MGR_CMD_MID), MGR_AppData.CmdPipe);
    if (status != CFE_SUCCESS)
    {
        CFE_EVS_SendEvent(MGR_SUB_CMD_ERR_EID, CFE_EVS_EventType_ERROR,
                          "Error Subscribing to HK Gnd Cmds, MID=0x%04X, RC=0x%08X", MGR_CMD_MID, (unsigned int)status);
        return status;
    }

    /*
    ** Subscribe to housekeeping (hk) message requests
    */
    status = CFE_SB_Subscribe(CFE_SB_ValueToMsgId(MGR_REQ_HK_MID), MGR_AppData.CmdPipe);
    if (status != CFE_SUCCESS)
    {
        CFE_EVS_SendEvent(MGR_SUB_REQ_HK_ERR_EID, CFE_EVS_EventType_ERROR,
                          "Error Subscribing to HK Request, MID=0x%04X, RC=0x%08X", MGR_REQ_HK_MID,
                          (unsigned int)status);
        return status;
    }

    status = CFE_SB_SubscribeLocal(CFE_SB_ValueToMsgId(MGR_WATCHDOG_REQ_MID), MGR_AppData.CmdPipe, 1);
    if (status != CFE_SUCCESS)
    {
        CFE_EVS_SendEvent(MGR_SUB_REQ_HK_ERR_EID, CFE_EVS_EventType_ERROR,
                          "Error subscribing to watchdog request, MID=0x%04X, RC=0x%08X",
                          MGR_WATCHDOG_REQ_MID, (unsigned int)status);
        return status;
    }

    /*
    ** Restore Housekeeping Telemetry from the file system.
    ** If the restore fails for any reason, the data will be cleared.
    ** This function will also set some values such as SpacecraftMode if necessary.
    */
    MGR_RestoreHkFile();
    CFE_MSG_Init(CFE_MSG_PTR(MGR_AppData.ModeConfig.TlmHeader), CFE_SB_ValueToMsgId(MGR_MODE_CFG_TLM_MID),
                 sizeof(MGR_AppData.ModeConfig));

    /*
    ** Always reset all counters during application initialization
    */
    MGR_ResetCounters();

    /*
     ** Send an information event that the app has initialized.
     ** This is useful for debugging the loading of individual applications.
     */
    status = CFE_EVS_SendEvent(MGR_STARTUP_INF_EID, CFE_EVS_EventType_INFORMATION,
                               "MGR App Initialized. Version %d.%d.%d.%d", MGR_MAJOR_VERSION, MGR_MINOR_VERSION,
                               MGR_REVISION, MGR_MISSION_REV);
    if (status != CFE_SUCCESS)
    {
        CFE_ES_WriteToSysLog("MGR: Error sending initialization event: 0x%08X\n", (unsigned int)status);
    }
    return status;
}

/*
** Process packets received on the MGR command pipe
*/
void MGR_ProcessCommandPacket(void)
{
    CFE_SB_MsgId_t MsgId = CFE_SB_INVALID_MSG_ID;
    CFE_MSG_GetMsgId(MGR_AppData.MsgPtr, &MsgId);
    switch (CFE_SB_MsgIdToValue(MsgId))
    {
        /*
        ** Ground Commands with command codes fall under the MGR_CMD_MID (Message ID)
        */
        case MGR_CMD_MID:
            MGR_ProcessGroundCommand();
            break;

        /*
        ** All other messages, other than ground commands, add to this case statement.
        */
        case MGR_REQ_HK_MID:
            MGR_ProcessTelemetryRequest();
            break;

        case MGR_WATCHDOG_REQ_MID:
            MGR_AcknowledgeWatchdogProgress(MGR_AppData.MsgPtr);
            break;

        /*
        ** All other invalid messages that this app doesn't recognize,
        ** increment the command error counter and log as an error event.
        */
        default:
            MGR_AppData.HkTelemetryPkt.CommandErrorCount++;
            CFE_EVS_SendEvent(MGR_PROCESS_CMD_ERR_EID, CFE_EVS_EventType_ERROR,
                              "MGR: Invalid command packet, MID = 0x%x", CFE_SB_MsgIdToValue(MsgId));
            break;
    }
    return;
}

/*
** Process ground commands
*/
void MGR_ProcessGroundCommand(void)
{
    CFE_SB_MsgId_t    MsgId       = CFE_SB_INVALID_MSG_ID;
    CFE_MSG_FcnCode_t CommandCode = 0;

    /*
    ** MsgId is only needed if the command code is not recognized. See default case
    */
    CFE_MSG_GetMsgId(MGR_AppData.MsgPtr, &MsgId);

    /*
    ** Ground Commands, by definition, have a command code (_CC) associated with them
    ** Pull this command code from the message and then process
    */
    CFE_MSG_GetFcnCode(MGR_AppData.MsgPtr, &CommandCode);
    switch (CommandCode)
    {
        /*
        ** NOOP Command
        */
        case MGR_NOOP_CC:
            /*
            ** First, verify the command length immediately after CC identification
            ** Note that VerifyCmdLength handles the command and command error counters
            */
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                /* Second, send EVS event on successful receipt ground commands*/
                CFE_EVS_SendEvent(MGR_CMD_NOOP_INF_EID, CFE_EVS_EventType_INFORMATION, "MGR: NOOP command received");
                /* Third, do the desired command action if applicable, in the case of NOOP it is no operation */
            }
            break;

        /*
        ** Reset Counters Command
        */
        case MGR_RESET_COUNTERS_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                CFE_EVS_SendEvent(MGR_CMD_RESET_INF_EID, CFE_EVS_EventType_INFORMATION,
                                  "MGR: RESET counters command received");
                MGR_ResetCounters();
            }
            break;

        /*
        ** Set Mode Command
        */
        case MGR_SET_MODE_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_U8_cmd_t)) == OS_SUCCESS)
            {
                MGR_U8_cmd_t *mode_cmd = (MGR_U8_cmd_t *)MGR_AppData.MsgPtr;
                if (mode_cmd->U8 < MGR_SAFE_MODE || mode_cmd->U8 > MGR_IDLE_MODE)
                {
                    MGR_RecordModeCommandError();
                    CFE_EVS_SendEvent(MGR_CMD_SETMODE_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: Invalid mode commanded [%d], mode remains [%d]", mode_cmd->U8,
                                      MGR_AppData.HkTelemetryPkt.SpacecraftMode);
                }
                else if (MGR_IsSafeMode(MGR_AppData.HkTelemetryPkt.SpacecraftMode))
                {
                    MGR_RecordModeCommandError();
                    CFE_EVS_SendEvent(MGR_CMD_SETMODE_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: SET_MODE blocked by safe latch; mode remains [%d]",
                                      MGR_AppData.HkTelemetryPkt.SpacecraftMode);
                }
#if !MGR_CFG_NOS3_MODE_OUTPUTS
                else if (mode_cmd->U8 == MGR_SCIENCE_MODE || mode_cmd->U8 == MGR_SCIENCE_REBOOT_MODE)
                {
                    MGR_RecordModeCommandError();
                    CFE_EVS_SendEvent(MGR_CMD_SETMODE_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: Experiment blocked; flight mode outputs are unmapped");
                }
#endif
                else if (mode_cmd->U8 == MGR_SCIENCE_REBOOT_MODE ||
                         (MGR_AppData.HkTelemetryPkt.SpacecraftMode == MGR_SCIENCE_MODE &&
                          mode_cmd->U8 != MGR_SAFE_MODE && mode_cmd->U8 != MGR_SAFE_REBOOT_MODE))
                {
                    MGR_RecordModeCommandError();
                    CFE_EVS_SendEvent(MGR_CMD_SETMODE_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: SET_MODE cannot resume or terminate Experiment; mode remains [%d]",
                                      MGR_AppData.HkTelemetryPkt.SpacecraftMode);
                }
#if MGR_CFG_NOS3_MODE_OUTPUTS
                else if (mode_cmd->U8 == MGR_SCIENCE_MODE)
                {
                    if (MGR_StartSimulatedExperiment())
                    {
                        CFE_EVS_SendEvent(MGR_CMD_SETMODE_INF_EID, CFE_EVS_EventType_INFORMATION,
                                          "MGR: Set mode command received [%d]", MGR_SCIENCE_MODE);
                    }
                    else
                    {
                        MGR_RecordModeCommandError();
                        CFE_EVS_SendEvent(MGR_CMD_SETMODE_ERR_EID, CFE_EVS_EventType_ERROR,
                                          "MGR: Experiment start rejected; requires Idle and fresh simulator checkout");
                        MGR_PublishHousekeeping();
                    }
                }
#endif
                else if (MGR_TransitionMode(mode_cmd->U8))
                {
                    CFE_EVS_SendEvent(MGR_CMD_SETMODE_INF_EID, CFE_EVS_EventType_INFORMATION,
                                      "MGR: Set mode command received [%d]", MGR_AppData.HkTelemetryPkt.SpacecraftMode);
                }
                else
                {
                    MGR_RecordModeCommandError();
                    MGR_PublishHousekeeping();
                }
            }
            break;

        /*
        ** Reboot Prep Command
        */
        case MGR_REBOOT_PREP_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                MGR_AppData.CheckoutExpiresMs = 0;
                if (MGR_AppData.HkTelemetryPkt.SpacecraftMode == MGR_SAFE_MODE)
                {
                    MGR_AppData.PlannedSafeReboot = true;
                    MGR_SaveHkFile();
                }
                else if (MGR_AppData.HkTelemetryPkt.SpacecraftMode != MGR_SAFE_REBOOT_MODE)
                {
                    MGR_TransitionMode(MGR_SAFE_REBOOT_MODE);
                }
                CFE_EVS_SendEvent(MGR_CMD_REBOOT_PREP_INF_EID, CFE_EVS_EventType_INFORMATION,
                                  "MGR: Reboot prep commanded, mode now [%d]",
                                  MGR_AppData.HkTelemetryPkt.SpacecraftMode);
            }
            break;

        /*
        ** Science Pass Counter Increment
        */
        case MGR_SCI_PASS_INC_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                MGR_AppData.HkTelemetryPkt.SciPassCount = MGR_AppData.HkTelemetryPkt.SciPassCount + 1;
                CFE_EVS_SendEvent(MGR_CMD_RESET_SCIPASS_INF_EID, CFE_EVS_EventType_INFORMATION,
                                  "MGR: Increment science pass counter command received, now %d",
                                  MGR_AppData.HkTelemetryPkt.SciPassCount);
            }
            break;

        /*
        ** Reset Science Pass Counter
        */
        case MGR_SCI_PASS_RESET_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                MGR_AppData.HkTelemetryPkt.SciPassCount = 0;
                CFE_EVS_SendEvent(MGR_CMD_RESET_SCIPASS_INF_EID, CFE_EVS_EventType_INFORMATION,
                                  "MGR: RESET science pass counter command received");
            }
            break;

        /*
        ** Set AK Config (Enabled/Disabled)
        */
        case MGR_SET_AK_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_U8_cmd_t)) == OS_SUCCESS)
            {
                MGR_U8_cmd_t *ak_cmd = (MGR_U8_cmd_t *)MGR_AppData.MsgPtr;

                if (ak_cmd->U8 <= 1)
                {
                    MGR_AppData.HkTelemetryPkt.AkConfig = ak_cmd->U8;
                    CFE_EVS_SendEvent(MGR_CMD_SETAK_INF_EID, CFE_EVS_EventType_INFORMATION,
                                      "MGR: En/Dis AK Region command received, value: [%d]",
                                      MGR_AppData.HkTelemetryPkt.AkConfig);
                }
                else
                {
                    CFE_EVS_SendEvent(MGR_CMD_SETAK_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: Invalid En/Dis AK Region command received [%d]", ak_cmd->U8);
                }
            }
            break;

        /*
        ** Set CONUS Config (Enabled/Disabled)
        */
        case MGR_SET_CONUS_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_U8_cmd_t)) == OS_SUCCESS)
            {
                MGR_U8_cmd_t *conus_cmd = (MGR_U8_cmd_t *)MGR_AppData.MsgPtr;

                if (conus_cmd->U8 <= 1)
                {
                    MGR_AppData.HkTelemetryPkt.ConusConfig = conus_cmd->U8;
                    CFE_EVS_SendEvent(MGR_CMD_SETCONUS_INF_EID, CFE_EVS_EventType_INFORMATION,
                                      "MGR: En/Dis CONUS Region command received, value: [%d]",
                                      MGR_AppData.HkTelemetryPkt.ConusConfig);
                }
                else
                {
                    CFE_EVS_SendEvent(MGR_CMD_SETCONUS_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: Invalid En/Dis CONUS Region command received [%d]", conus_cmd->U8);
                }
            }

            break;

        /*
        ** Set HI Config (Enabled/Disabled)
        */
        case MGR_SET_HI_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_U8_cmd_t)) == OS_SUCCESS)
            {
                MGR_U8_cmd_t *hi_cmd = (MGR_U8_cmd_t *)MGR_AppData.MsgPtr;

                if (hi_cmd->U8 <= 1)
                {
                    MGR_AppData.HkTelemetryPkt.HiConfig = hi_cmd->U8;
                    CFE_EVS_SendEvent(MGR_CMD_SETHI_INF_EID, CFE_EVS_EventType_INFORMATION,
                                      "MGR: En/Dis HI Region command received, value: [%d]",
                                      MGR_AppData.HkTelemetryPkt.HiConfig);
                }
                else
                {
                    CFE_EVS_SendEvent(MGR_CMD_SETHI_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: Invalid En/Dis HI Region command received [%d]", hi_cmd->U8);
                }
            }
            break;

        /*
        ** Update Science Status Command
        ** NOTE: NOT sent from the ground, sent by RTSs for telemetry usage by operators
        ** Indicates what science is/has happened
        */
        case MGR_UPDATE_SCI_STATUS_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_U8_cmd_t)) == OS_SUCCESS)
            {
                MGR_U8_cmd_t *status_cmd = (MGR_U8_cmd_t *)MGR_AppData.MsgPtr;
                if (status_cmd->U8 > SS_EXITED_SCIENCE_MODE)
                {
                    CFE_EVS_SendEvent(MGR_CMD_UPDATE_SCI_STATUS_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: Invalid science status update, received [%d], status remains [%d]",
                                      status_cmd->U8, MGR_AppData.HkTelemetryPkt.ScienceStatus);
                }
                else
                {
                    MGR_AppData.HkTelemetryPkt.ScienceStatus = status_cmd->U8;
                    CFE_EVS_SendEvent(MGR_CMD_UPDATE_SCI_STATUS_INF_EID, CFE_EVS_EventType_INFORMATION,
                                      "MGR: Set science status command received [%d]",
                                      MGR_AppData.HkTelemetryPkt.ScienceStatus);
                }
            }
            break;

        /*
        ** Dedicated operator release of the safe mode latch (FSW-2).
        */
        case MGR_EXIT_SAFE_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                if (MGR_IsSafeMode(MGR_AppData.HkTelemetryPkt.SpacecraftMode))
                {
                    uint8 previous_mode = MGR_AppData.HkTelemetryPkt.SpacecraftMode;
                    MGR_TransitionMode(MGR_IDLE_MODE);
                    CFE_EVS_SendEvent(MGR_CMD_EXITSAFE_INF_EID, CFE_EVS_EventType_INFORMATION,
                                      "MGR: EXIT_SAFE accepted; mode [%d] -> IDLE [%d]", previous_mode, MGR_IDLE_MODE);
                }
                else
                {
                    MGR_RecordModeCommandError();
                    CFE_EVS_SendEvent(MGR_CMD_EXITSAFE_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: EXIT_SAFE rejected outside safe modes; mode remains [%d]",
                                      MGR_AppData.HkTelemetryPkt.SpacecraftMode);
                }
            }
            break;

        case MGR_NOS3_TEST_TRANSITION_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_U8_cmd_t)) == OS_SUCCESS)
            {
                const uint8 event = ((const MGR_U8_cmd_t *)MGR_AppData.MsgPtr)->U8;
#if MGR_CFG_NOS3_MODE_OUTPUTS
                if (MGR_ApplySimulatedTransition(event))
                {
                    CFE_EVS_SendEvent(MGR_TEST_TRANSITION_INF_EID, CFE_EVS_EventType_INFORMATION,
                                      "MGR: Simulator transition stimulus [%u] accepted", (unsigned int)event);
                    break;
                }
#endif
                MGR_RecordModeCommandError();
                CFE_EVS_SendEvent(MGR_TEST_TRANSITION_ERR_EID, CFE_EVS_EventType_ERROR,
                                  "MGR: Simulator transition stimulus [%u] rejected", (unsigned int)event);
            }
            break;

        case MGR_ABORT_EXPERIMENT_CC:
            if (MGR_VerifyCmdLength(MGR_AppData.MsgPtr, sizeof(MGR_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                if (MGR_AppData.HkTelemetryPkt.SpacecraftMode == MGR_SCIENCE_MODE)
                {
                    MGR_EndExperiment("ground abort");
                }
                else
                {
                    MGR_RecordModeCommandError();
                    CFE_EVS_SendEvent(MGR_TEST_TRANSITION_ERR_EID, CFE_EVS_EventType_ERROR,
                                      "MGR: Abort rejected outside Experiment");
                }
            }
            break;

        /*
        ** Invalid Command Codes
        */
        default:
            /* Increment the error counter upon receipt of an invalid command */
            MGR_AppData.HkTelemetryPkt.CommandErrorCount++;
            CFE_EVS_SendEvent(MGR_CMD_ERR_EID, CFE_EVS_EventType_ERROR,
                              "MGR: Invalid command code for packet, MID = 0x%x, cmdCode = 0x%x",
                              CFE_SB_MsgIdToValue(MsgId), CommandCode);
            break;
    }
    return;
}

/*
** Process Telemetry Request - Triggered in response to a telemetery request
*/
void MGR_ProcessTelemetryRequest(void)
{
    CFE_SB_MsgId_t    MsgId       = CFE_SB_INVALID_MSG_ID;
    CFE_MSG_FcnCode_t CommandCode = 0;

    /* MsgId is only needed if the command code is not recognized. See default case */
    CFE_MSG_GetMsgId(MGR_AppData.MsgPtr, &MsgId);

    /* Pull this command code from the message and then process */
    CFE_MSG_GetFcnCode(MGR_AppData.MsgPtr, &CommandCode);
    switch (CommandCode)
    {
        case MGR_REQ_HK_TLM:
            MGR_ReportHousekeeping();
            break;

        /*
        ** Invalid Command Codes
        */
        default:
            /* Increment the error counter upon receipt of an invalid command */
            MGR_AppData.HkTelemetryPkt.CommandErrorCount++;
            CFE_EVS_SendEvent(MGR_DEVICE_TLM_ERR_EID, CFE_EVS_EventType_ERROR,
                              "MGR: Invalid command code for packet, MID = 0x%x, cmdCode = 0x%x",
                              CFE_SB_MsgIdToValue(MsgId), CommandCode);
            break;
    }
    return;
}

/*
** Report Application Housekeeping
*/
void MGR_ReportHousekeeping(void)
{
    OS_time_t temp_time = {0};

    /* Update stored time */
    if (OS_GetLocalTime(&temp_time) == OS_SUCCESS)
    {
        MGR_AppData.HkTelemetryPkt.TimeTics = temp_time.ticks;
    }

    /* Time stamp and publish housekeeping telemetry */
    MGR_PublishHousekeeping();

    /* Save Hk file*/
    MGR_SaveHkFile();
    OS_printf("MGR: TimeTics = %lld \n", (long long)MGR_AppData.HkTelemetryPkt.TimeTics);

    return;
}

/*
** Reset all global counter variables
*/
void MGR_ResetCounters(void)
{
    MGR_AppData.HkTelemetryPkt.CommandErrorCount = 0;
    MGR_AppData.HkTelemetryPkt.CommandCount      = 0;
    return;
}

/*
** Save the MGR Hk data to a file
*/
void MGR_SaveHkFile(void)
{
    const char *pending_path = MGR_CFG_FILE_PATH ".tmp";
    osal_id_t osal_fd;
    uint8 snapshot[sizeof(MGR_Hk_tlm_t) + 1];
    size_t snapshot_size = sizeof(MGR_Hk_tlm_t);

    memcpy(snapshot, &MGR_AppData.HkTelemetryPkt, snapshot_size);
    if (MGR_AppData.PlannedSafeReboot)
    {
        /* Preserve SAFE in telemetry and store preparation separately from the packet. */
        snapshot[snapshot_size++] = MGR_SAVED_PLANNED_SAFE_REBOOT;
    }

    /* Replace the previous snapshot only after a complete write. A restart
     * must never restore a partially written packet. */
    if (OS_OpenCreate(&osal_fd, pending_path, OS_FILE_FLAG_CREATE | OS_FILE_FLAG_TRUNCATE, OS_WRITE_ONLY) == OS_SUCCESS)
    {
        int32 written = OS_write(osal_fd, snapshot, snapshot_size);
        int32 closed = OS_close(osal_fd);
        if (written == (int32)snapshot_size && closed == OS_SUCCESS &&
            OS_rename(pending_path, MGR_CFG_FILE_PATH) == OS_SUCCESS)
        {
            return;
        }
    }
    OS_remove(pending_path);
    CFE_EVS_SendEvent(MGR_HK_SAVE_ERR_EID, CFE_EVS_EventType_ERROR, "MGR: Could not save mode [%d] to %s",
                      MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_CFG_FILE_PATH);
}

/*
** Restore the MGR HK data from a file
*/
void MGR_RestoreHkFile(void)
{
    const size_t payload_offset = offsetof(MGR_Hk_tlm_t, CommandErrorCount);
    const size_t mode_offset = offsetof(MGR_Hk_tlm_t, SpacecraftMode);
    const size_t packet_size = sizeof(MGR_Hk_tlm_t);
    uint8 saved[sizeof(MGR_Hk_tlm_t) + 2];
    bool planned_safe_reboot = false;
    osal_id_t osal_fd;
    uint8 saved_mode;

    /* cFE initializes the whole packet. Keep the new header and restore only
     * data from a complete saved packet. */
    CFE_MSG_Init(CFE_MSG_PTR(MGR_AppData.HkTelemetryPkt.TlmHeader), CFE_SB_ValueToMsgId(MGR_HK_TLM_MID),
                 MGR_HK_TLM_LNGTH);
    MGR_AppData.PlannedSafeReboot = false;
    if (OS_OpenCreate(&osal_fd, MGR_CFG_FILE_PATH, OS_FILE_FLAG_NONE, OS_READ_ONLY) == OS_SUCCESS)
    {
        int32 size_read = OS_TimedRead(osal_fd, saved, sizeof(saved), 500);
        OS_close(osal_fd);
        planned_safe_reboot = size_read == (int32)(packet_size + 1) && saved[mode_offset] == MGR_SAFE_MODE &&
                              saved[packet_size] == MGR_SAVED_PLANNED_SAFE_REBOOT;
        if ((size_read == (int32)packet_size || planned_safe_reboot) && saved[mode_offset] >= MGR_SAFE_MODE &&
            saved[mode_offset] <= MGR_IDLE_MODE)
        {
            memcpy((uint8 *)&MGR_AppData.HkTelemetryPkt + payload_offset, saved + payload_offset,
                   packet_size - payload_offset);
        }
    }

    saved_mode = MGR_AppData.HkTelemetryPkt.SpacecraftMode;
    MGR_AppData.HkTelemetryPkt.SpacecraftMode = MGR_SelectBootMode(saved_mode, MGR_CFG_CANONICAL_SAFE_BOOT);

    if (MGR_CFG_CANONICAL_SAFE_BOOT)
    {
        /* This launch policy applies to every cause, including an unknown reset cause. */
        OS_printf("MGR: Supervised startup selects SAFE\n");
    }
    else if (saved_mode == MGR_SAFE_REBOOT_MODE || planned_safe_reboot)
    {
        MGR_AppData.HkTelemetryPkt.BootCounter++;
    }
    else
    {
        MGR_AppData.HkTelemetryPkt.AnomRebootCtr++;
        OS_printf("MGR: Anomalous reboot, mode [%d]\n", MGR_AppData.HkTelemetryPkt.SpacecraftMode);
    }

#if MGR_CFG_RESTORE_LOCAL_TIME
    /* The physical MK3 uses its existing OS wall clock across restarts. */
    OS_time_t temp_time = {0};

    if (OS_GetLocalTime(&temp_time) == OS_SUCCESS &&
        (MGR_CFG_REBOOT_TIME_TIC_OFFSET != 0 || MGR_AppData.HkTelemetryPkt.TimeTics != 0))
    {
        temp_time.ticks += MGR_CFG_REBOOT_TIME_TIC_OFFSET + MGR_AppData.HkTelemetryPkt.TimeTics;
        OS_SetLocalTime(&temp_time);
    }
#endif
}

/*
** Verify command packet length matches expected
*/
int32 MGR_VerifyCmdLength(CFE_MSG_Message_t *msg, uint16 expected_length)
{
    int32             status        = OS_SUCCESS;
    CFE_SB_MsgId_t    msg_id        = CFE_SB_INVALID_MSG_ID;
    CFE_MSG_FcnCode_t cmd_code      = 0;
    size_t            actual_length = 0;

    CFE_MSG_GetSize(msg, &actual_length);
    if (expected_length == actual_length)
    {
        /* Count valid length until the command-specific validation runs. */
        MGR_AppData.HkTelemetryPkt.CommandCount++;
    }
    else
    {
        CFE_MSG_GetMsgId(msg, &msg_id);
        CFE_MSG_GetFcnCode(msg, &cmd_code);

        CFE_EVS_SendEvent(MGR_LEN_ERR_EID, CFE_EVS_EventType_ERROR,
                          "Invalid msg length: ID = 0x%X,  CC = %d, Len = %zu, Expected = %d",
                          CFE_SB_MsgIdToValue(msg_id), cmd_code, actual_length, expected_length);

        status = OS_ERROR;

        /* Increment the command error counter upon receipt of an invalid command */
        MGR_AppData.HkTelemetryPkt.CommandErrorCount++;
    }
    return status;
}
