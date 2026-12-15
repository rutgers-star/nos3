/*******************************************************************************
** File: dce_app.c
**
** Purpose:
**   DCE app main task: initialization, Software Bus command handling,
**   housekeeping, enable and disable. The serial link runs in dce_link.c.
**
*******************************************************************************/
#include <string.h>

#include "dce_app.h"

DCE_AppData_t DCE_AppData;

/* Link-cycle events can repeat at the poll rate; send the first 16 only. */
static CFE_EVS_BinFilter_t DCE_EventFilters[] = {
    {DCE_LINK_ERR_EID, CFE_EVS_FIRST_16_STOP},
    {DCE_ENCODE_ERR_EID, CFE_EVS_FIRST_16_STOP},
    {DCE_CTRL_REJECT_EID, CFE_EVS_FIRST_16_STOP},
    {DCE_LAYOUT_ERR_EID, CFE_EVS_FIRST_16_STOP},
};

/* MGR mode as last reported; Safe and "not yet reported" both inhibit the wheels. */
#define DCE_MGR_MODE_UNKNOWN 2u

static const char *DCE_WcmdText(int32 rc)
{
    switch (rc)
    {
        case DCE_WCMD_WRONG_SOURCE:
            return "another source has the wheels";
        case DCE_WCMD_BAD_MASK:
            return "wheel mask names no configured wheel or an unconfigured one";
        case DCE_WCMD_OUT_OF_RANGE:
            return "value outside the table limits";
        case DCE_WCMD_SAFE_INHIBIT:
            return "MGR reports Safe, or its mode has not been reported yet";
        case DCE_WCMD_FAULTED:
            return "every selected wheel has a latched fault";
        case DCE_WCMD_BAD_SOURCE:
            return "unknown source";
        case DCE_WCMD_UNSUPPORTED:
            return "this DCE cannot do that for a single wheel";
        default:
            return "rejected";
    }
}

void DCE_AppMain(void)
{
    int32 status;

    CFE_ES_PerfLogEntry(DCE_PERF_ID);

    status = DCE_AppInit();
    if (status != CFE_SUCCESS)
    {
        DCE_AppData.RunStatus = CFE_ES_RunStatus_APP_ERROR;
    }

    while (CFE_ES_RunLoop(&DCE_AppData.RunStatus) == true)
    {
        CFE_ES_PerfLogExit(DCE_PERF_ID);
        status = CFE_SB_ReceiveBuffer((CFE_SB_Buffer_t **)&DCE_AppData.MsgPtr, DCE_AppData.CmdPipe,
                                      CFE_SB_PEND_FOREVER);
        CFE_ES_PerfLogEntry(DCE_PERF_ID);

        if (status == CFE_SUCCESS)
        {
            DCE_ProcessCommandPacket();
        }
        else
        {
            CFE_EVS_SendEvent(DCE_PIPE_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: SB pipe read error, RC=0x%08X",
                              (unsigned int)status);
            DCE_AppData.RunStatus = CFE_ES_RunStatus_APP_ERROR;
        }
    }

    /* Leave the wheels idle and the port closed on any exit. */
    if (DCE_AppData.HkTlm.Enabled)
    {
        DCE_Disable();
    }

    CFE_ES_PerfLogExit(DCE_PERF_ID);
    CFE_ES_ExitApp(DCE_AppData.RunStatus);
}

int32 DCE_AppInit(void)
{
    int32 status;

    memset(&DCE_AppData, 0, sizeof(DCE_AppData));
    DCE_AppData.RunStatus = CFE_ES_RunStatus_APP_RUN;

    status = CFE_EVS_Register(DCE_EventFilters, sizeof(DCE_EventFilters) / sizeof(DCE_EventFilters[0]),
                              CFE_EVS_EventFilter_BINARY);
    if (status != CFE_SUCCESS)
    {
        CFE_ES_WriteToSysLog("DCE: Error registering for event services: 0x%08X\n", (unsigned int)status);
        return status;
    }

    status = CFE_SB_CreatePipe(&DCE_AppData.CmdPipe, DCE_PIPE_DEPTH, "DCE_CMD_PIPE");
    if (status != CFE_SUCCESS)
    {
        CFE_EVS_SendEvent(DCE_PIPE_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Error creating SB pipe, RC=0x%08X",
                          (unsigned int)status);
        return status;
    }

    {
        const CFE_SB_MsgId_Atom_t mids[] = {DCE_CMD_MID, DCE_REQ_HK_MID, DCE_SPEED_REQ_MID, MGR_HK_TLM_MID};
        size_t                    i;

        for (i = 0; i < sizeof(mids) / sizeof(mids[0]); i++)
        {
            status = CFE_SB_Subscribe(CFE_SB_ValueToMsgId(mids[i]), DCE_AppData.CmdPipe);
            if (status != CFE_SUCCESS)
            {
                CFE_EVS_SendEvent(DCE_SUB_ERR_EID, CFE_EVS_EventType_ERROR,
                                  "DCE: Error subscribing to MID 0x%04X, RC=0x%08X", (unsigned int)mids[i],
                                  (unsigned int)status);
                return status;
            }
        }
    }

    CFE_MSG_Init(CFE_MSG_PTR(DCE_AppData.HkTlm.TlmHeader), CFE_SB_ValueToMsgId(DCE_HK_TLM_MID),
                 sizeof(DCE_AppData.HkTlm));
    CFE_MSG_Init(CFE_MSG_PTR(DCE_AppData.WheelTlm.TlmHeader), CFE_SB_ValueToMsgId(DCE_WHEEL_TLM_MID),
                 sizeof(DCE_AppData.WheelTlm));

    status = OS_MutSemCreate(&DCE_AppData.Mutex, "DCE_MUTEX", 0);
    if (status != OS_SUCCESS)
    {
        CFE_EVS_SendEvent(DCE_TASK_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Error creating mutex, RC=%d",
                          (int)status);
        return status;
    }
    status = OS_BinSemCreate(&DCE_AppData.LinkExitSem, DCE_LINK_EXIT_SEM_NAME, 0, 0);
    if (status != OS_SUCCESS)
    {
        CFE_EVS_SendEvent(DCE_TASK_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Error creating link semaphore, RC=%d",
                          (int)status);
        return status;
    }

    status = CFE_TBL_Register(&DCE_AppData.TblHandle, DCE_CONFIG_TABLE_NAME, sizeof(DCE_Config_t),
                              CFE_TBL_OPT_DEFAULT, DCE_TableValidate);
    if (status != CFE_SUCCESS)
    {
        CFE_EVS_SendEvent(DCE_TABLE_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Error registering table, RC=0x%08X",
                          (unsigned int)status);
        return status;
    }
    status = CFE_TBL_Load(DCE_AppData.TblHandle, CFE_TBL_SRC_FILE, DCE_CONFIG_TABLE_FILE);
    if (status != CFE_SUCCESS)
    {
        /* Keep running so the ground can load a table; ENABLE refuses until one is valid. */
        CFE_EVS_SendEvent(DCE_TABLE_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Error loading %s, RC=0x%08X",
                          DCE_CONFIG_TABLE_FILE, (unsigned int)status);
    }

    DCE_AppData.HkTlm.ProtoAvailable = (DCE_Proto_Supported(DCE_PROTO_GEN3) != DCE_PROTO_ERR_UNAVAILABLE) ? 1u : 0u;
    DCE_AppData.HkTlm.SafeInhibit    = DCE_MGR_MODE_UNKNOWN;
    DCE_AppData.Wheels.SafeInhibit   = true;

    status = CFE_EVS_SendEvent(DCE_STARTUP_INF_EID, CFE_EVS_EventType_INFORMATION,
                               "DCE App Initialized. Version %d.%d.%d.%d, protocol layer %s", DCE_MAJOR_VERSION,
                               DCE_MINOR_VERSION, DCE_REVISION, DCE_MISSION_REV,
                               DCE_AppData.HkTlm.ProtoAvailable ? "present" : "absent");
    return status;
}

int32 DCE_TableValidate(void *TblPtr)
{
    const DCE_Config_t *cfg = (const DCE_Config_t *)TblPtr;
    DCE_Proto_Gen_t     gen;
    int32               field;

    gen   = (cfg->Generation == 4u) ? DCE_PROTO_GEN4 : DCE_PROTO_GEN3;
    field = DCE_Wheels_ValidateConfig(cfg, DCE_Proto_MaxSpeedRpm(gen), DCE_Proto_MaxTorqueNm(gen));
    if (field != 0)
    {
        CFE_EVS_SendEvent(DCE_TABLE_ERR_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Config table rejected at field %d (DCE_Config_t order)", (int)field);
        return -field;
    }
    return CFE_SUCCESS;
}

void DCE_ProcessCommandPacket(void)
{
    CFE_SB_MsgId_t    MsgId = CFE_SB_INVALID_MSG_ID;
    CFE_MSG_FcnCode_t cc    = 0;

    CFE_MSG_GetMsgId(DCE_AppData.MsgPtr, &MsgId);
    switch (CFE_SB_MsgIdToValue(MsgId))
    {
        case DCE_CMD_MID:
            DCE_ProcessGroundCommand();
            break;

        case DCE_REQ_HK_MID:
            CFE_MSG_GetFcnCode(DCE_AppData.MsgPtr, &cc);
            if (cc == DCE_REQ_HK_TLM && DCE_VerifyCmdLength(DCE_AppData.MsgPtr, sizeof(DCE_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                DCE_ReportHousekeeping();
            }
            break;

        case DCE_SPEED_REQ_MID:
            DCE_ProcessSpeedRequest();
            break;

        case MGR_HK_TLM_MID:
            DCE_ProcessMgrHk();
            break;

        default:
            DCE_AppData.HkTlm.CommandErrorCount++;
            CFE_EVS_SendEvent(DCE_PROCESS_CMD_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Invalid packet, MID = 0x%x",
                              (unsigned int)CFE_SB_MsgIdToValue(MsgId));
            break;
    }
}

/* Count and report the result of a wheel command. */
static void DCE_WheelCmdResult(int32 rc, const char *name)
{
    if (rc == DCE_WCMD_OK)
    {
        DCE_AppData.HkTlm.CommandCount++;
        CFE_EVS_SendEvent(DCE_WHEEL_CMD_INF_EID, CFE_EVS_EventType_INFORMATION, "DCE: %s accepted", name);
    }
    else
    {
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_WHEEL_CMD_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: %s rejected: %s", name,
                          DCE_WcmdText(rc));
    }
}

static bool DCE_RequireEnabled(const char *name)
{
    if (!DCE_AppData.HkTlm.Enabled)
    {
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_WHEEL_CMD_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: %s rejected: DCE not enabled", name);
        return false;
    }
    return true;
}

void DCE_ProcessGroundCommand(void)
{
    CFE_MSG_FcnCode_t cc  = 0;
    CFE_MSG_Message_t *msg = DCE_AppData.MsgPtr;
    int32             rc;
    uint32            now;

    CFE_MSG_GetFcnCode(msg, &cc);
    switch (cc)
    {
        case DCE_NOOP_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                DCE_AppData.HkTlm.CommandCount++;
                CFE_EVS_SendEvent(DCE_NOOP_INF_EID, CFE_EVS_EventType_INFORMATION, "DCE: NOOP, version %d.%d.%d.%d",
                                  DCE_MAJOR_VERSION, DCE_MINOR_VERSION, DCE_REVISION, DCE_MISSION_REV);
            }
            break;

        case DCE_RESET_COUNTERS_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                DCE_ResetCounters();
            }
            break;

        case DCE_ENABLE_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                DCE_Enable();
            }
            break;

        case DCE_DISABLE_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_NoArgs_cmd_t)) == OS_SUCCESS)
            {
                if (DCE_AppData.HkTlm.Enabled)
                {
                    DCE_AppData.HkTlm.CommandCount++;
                    DCE_Disable();
                }
                else
                {
                    DCE_AppData.HkTlm.CommandErrorCount++;
                    CFE_EVS_SendEvent(DCE_DISABLE_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Disable failed, not enabled");
                }
            }
            break;

        case DCE_SET_SOURCE_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_SetSource_cmd_t)) == OS_SUCCESS && DCE_RequireEnabled("SET_SOURCE"))
            {
                const DCE_SetSource_cmd_t *cmd = (const DCE_SetSource_cmd_t *)msg;

                now = DCE_NowMs();
                OS_MutSemTake(DCE_AppData.Mutex);
                rc = DCE_Wheels_SetSource(&DCE_AppData.Wheels, cmd->Source, now);
                DCE_AppData.HkTlm.Source = DCE_AppData.Wheels.Source;
                OS_MutSemGive(DCE_AppData.Mutex);
                DCE_WheelCmdResult(rc, "SET_SOURCE");
            }
            break;

        case DCE_SET_SPEED_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_SetSpeed_cmd_t)) == OS_SUCCESS && DCE_RequireEnabled("SET_SPEED"))
            {
                const DCE_SetSpeed_cmd_t *cmd = (const DCE_SetSpeed_cmd_t *)msg;
                float                     rpm[DCE_WHEELS_MAX];

                memcpy(rpm, cmd->Rpm, sizeof(rpm));
                OS_MutSemTake(DCE_AppData.Mutex);
                rc = DCE_Wheels_GroundSpeed(&DCE_AppData.Wheels, cmd->WheelMask, rpm,
                                            DCE_AppData.Wheels.Cfg.MaxRampRpmPerSec);
                OS_MutSemGive(DCE_AppData.Mutex);
                DCE_WheelCmdResult(rc, "SET_SPEED");
            }
            break;

        case DCE_HOLD_SPEED_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_HoldSpeed_cmd_t)) == OS_SUCCESS && DCE_RequireEnabled("HOLD_SPEED"))
            {
                const DCE_HoldSpeed_cmd_t *cmd = (const DCE_HoldSpeed_cmd_t *)msg;
                float                      rpm[DCE_WHEELS_MAX];
                float                      ramp = cmd->RampRpmPerSec;

                memcpy(rpm, cmd->Rpm, sizeof(rpm));
                OS_MutSemTake(DCE_AppData.Mutex);
                rc = DCE_Wheels_GroundSpeed(&DCE_AppData.Wheels, cmd->WheelMask, rpm, ramp);
                OS_MutSemGive(DCE_AppData.Mutex);
                DCE_WheelCmdResult(rc, "HOLD_SPEED");
            }
            break;

        case DCE_SET_TORQUE_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_SetTorque_cmd_t)) == OS_SUCCESS && DCE_RequireEnabled("SET_TORQUE"))
            {
                const DCE_SetTorque_cmd_t *cmd = (const DCE_SetTorque_cmd_t *)msg;
                float                      torque_nm[DCE_WHEELS_MAX];
                unsigned                   i;

                for (i = 0; i < DCE_WHEELS_MAX; i++)
                {
                    torque_nm[i] = cmd->TorqueMilliNm[i] * 0.001f;
                }
                now = DCE_NowMs();
                OS_MutSemTake(DCE_AppData.Mutex);
                rc = DCE_Wheels_GroundTorque(&DCE_AppData.Wheels, cmd->WheelMask, torque_nm, cmd->DurationSec, now);
                OS_MutSemGive(DCE_AppData.Mutex);
                DCE_WheelCmdResult(rc, "SET_TORQUE");
            }
            break;

        case DCE_IDLE_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_WheelMask_cmd_t)) == OS_SUCCESS && DCE_RequireEnabled("IDLE"))
            {
                const DCE_WheelMask_cmd_t *cmd = (const DCE_WheelMask_cmd_t *)msg;

                OS_MutSemTake(DCE_AppData.Mutex);
                rc = DCE_Wheels_Idle(&DCE_AppData.Wheels, cmd->WheelMask);
                DCE_AppData.HkTlm.Source = DCE_AppData.Wheels.Source;
                OS_MutSemGive(DCE_AppData.Mutex);
                DCE_WheelCmdResult(rc, "IDLE");
            }
            break;

        case DCE_CLEAR_FAULT_CC:
            if (DCE_VerifyCmdLength(msg, sizeof(DCE_WheelMask_cmd_t)) == OS_SUCCESS &&
                DCE_RequireEnabled("CLEAR_FAULT"))
            {
                const DCE_WheelMask_cmd_t *cmd = (const DCE_WheelMask_cmd_t *)msg;

                OS_MutSemTake(DCE_AppData.Mutex);
                rc = DCE_Wheels_ClearFault(&DCE_AppData.Wheels, cmd->WheelMask);
                OS_MutSemGive(DCE_AppData.Mutex);
                DCE_WheelCmdResult(rc, "CLEAR_FAULT");
            }
            break;

        case DCE_RAW_PWM_CC:
            /* Reserved for a bench-only build; this build has no raw PWM path. */
            DCE_AppData.HkTlm.CommandErrorCount++;
            CFE_EVS_SendEvent(DCE_CMD_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: RAW_PWM is not available in this build");
            break;

        default:
            DCE_AppData.HkTlm.CommandErrorCount++;
            CFE_EVS_SendEvent(DCE_CMD_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Invalid command code %u",
                              (unsigned int)cc);
            break;
    }
}

void DCE_ProcessSpeedRequest(void)
{
    const DCE_SpeedReq_cmd_t *cmd = (const DCE_SpeedReq_cmd_t *)DCE_AppData.MsgPtr;
    float                     rpm[DCE_WHEELS_MAX];
    int32                     rc;
    uint32                    now;

    if (DCE_VerifyCmdLength(DCE_AppData.MsgPtr, sizeof(DCE_SpeedReq_cmd_t)) != OS_SUCCESS)
    {
        DCE_AppData.HkTlm.CtrlRejects++;
        return;
    }
    DCE_AppData.HkTlm.CtrlRequests++;
    if (!DCE_AppData.HkTlm.Enabled)
    {
        DCE_AppData.HkTlm.CtrlRejects++;
        CFE_EVS_SendEvent(DCE_CTRL_REJECT_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Controller speed request rejected: DCE not enabled");
        return;
    }

    memcpy(rpm, cmd->Rpm, sizeof(rpm));
    now = DCE_NowMs();
    OS_MutSemTake(DCE_AppData.Mutex);
    rc = DCE_Wheels_ControllerSpeed(&DCE_AppData.Wheels, cmd->WheelMask, rpm, now);
    OS_MutSemGive(DCE_AppData.Mutex);
    if (rc != DCE_WCMD_OK)
    {
        DCE_AppData.HkTlm.CtrlRejects++;
        CFE_EVS_SendEvent(DCE_CTRL_REJECT_EID, CFE_EVS_EventType_ERROR, "DCE: Controller speed request rejected: %s",
                          DCE_WcmdText(rc));
    }
}

void DCE_ProcessMgrHk(void)
{
    const MGR_Hk_tlm_t *mgr  = (const MGR_Hk_tlm_t *)DCE_AppData.MsgPtr;
    size_t              size = 0;
    bool                safe;
    uint8               was;

    if (CFE_MSG_GetSize(DCE_AppData.MsgPtr, &size) != CFE_SUCCESS || size != sizeof(MGR_Hk_tlm_t))
    {
        return;
    }
    safe = (mgr->SpacecraftMode == MGR_SAFE_MODE) || (mgr->SpacecraftMode == MGR_SAFE_REBOOT_MODE);

    OS_MutSemTake(DCE_AppData.Mutex);
    was = DCE_AppData.HkTlm.SafeInhibit;
    DCE_Wheels_SetSafe(&DCE_AppData.Wheels, safe);
    DCE_AppData.HkTlm.SafeInhibit = safe ? 1u : 0u;
    DCE_AppData.HkTlm.Source      = DCE_AppData.Wheels.Source;
    OS_MutSemGive(DCE_AppData.Mutex);

    if (was != DCE_AppData.HkTlm.SafeInhibit)
    {
        CFE_EVS_SendEvent(DCE_SAFE_INF_EID, CFE_EVS_EventType_INFORMATION,
                          safe ? "DCE: MGR reports Safe; wheels idled and commanding inhibited"
                               : "DCE: MGR reports a non-Safe mode; wheel commanding allowed");
    }
}

void DCE_ReportHousekeeping(void)
{
    DCE_Hk_tlm_t *hk = &DCE_AppData.HkTlm;
    unsigned      i;

    OS_MutSemTake(DCE_AppData.Mutex);
    hk->Source = DCE_AppData.Wheels.Source;
    for (i = 0; i < DCE_MSG_WHEELS; i++)
    {
        hk->FaultLatched[i] = DCE_AppData.Wheels.Fault[i];
    }
    hk->DceAcceptCount      = DCE_AppData.Wheels.Tlm.cmd_accept_count;
    hk->DceRejectCount      = DCE_AppData.Wheels.Tlm.cmd_reject_count;
    hk->DceLastRejectStatus = DCE_AppData.Wheels.Tlm.last_reject_status;
    hk->LinkCycles          = DCE_AppData.LinkSnap.LinkCycles;
    hk->Writes              = DCE_AppData.LinkSnap.Writes;
    hk->WriteErrors         = DCE_AppData.LinkSnap.WriteErrors;
    hk->EncodeErrors        = DCE_AppData.LinkSnap.EncodeErrors;
    hk->Reads               = DCE_AppData.LinkSnap.Reads;
    hk->RepliesOk           = DCE_AppData.LinkSnap.RepliesOk;
    hk->ReplyTimeouts       = DCE_AppData.LinkSnap.ReplyTimeouts;
    hk->LayoutBad           = DCE_AppData.LinkSnap.LayoutBad;
    hk->BadCheck            = DCE_AppData.LinkSnap.BadCheck;
    hk->BadFrame            = DCE_AppData.LinkSnap.BadFrame;
    hk->UnexpectedBytes     = DCE_AppData.LinkSnap.UnexpectedBytes;
    hk->LastReplyOk         = DCE_AppData.LinkSnap.LastReplyOk;
    hk->CtrlSaturations     = DCE_AppData.Wheels.CtrlSaturationCount;
    hk->CtrlTimeouts        = DCE_AppData.Wheels.CtrlTimeoutCount;
    hk->FaultLatches        = DCE_AppData.Wheels.FaultLatchCount;
    OS_MutSemGive(DCE_AppData.Mutex);

    CFE_SB_TimeStampMsg(CFE_MSG_PTR(hk->TlmHeader));
    CFE_SB_TransmitMsg(CFE_MSG_PTR(hk->TlmHeader), true);

    /* Let table services apply a pending table update. It takes effect at the next ENABLE. */
    CFE_TBL_Manage(DCE_AppData.TblHandle);
}

void DCE_ResetCounters(void)
{
    DCE_Hk_tlm_t *hk = &DCE_AppData.HkTlm;

    OS_MutSemTake(DCE_AppData.Mutex);
    hk->CommandCount      = 0;
    hk->CommandErrorCount = 0;
    hk->CtrlRequests      = 0;
    hk->CtrlRejects       = 0;
    if (atomic_load(&DCE_AppData.LinkRun))
    {
        DCE_AppData.LinkResetReq = true; /* The link task owns its counters */
    }
    else
    {
        DCE_LinkResetCounters();
    }
    memset(&DCE_AppData.LinkSnap, 0, sizeof(DCE_AppData.LinkSnap));
    DCE_AppData.Wheels.CtrlSaturationCount = 0;
    DCE_AppData.Wheels.CtrlTimeoutCount    = 0;
    DCE_AppData.Wheels.FaultLatchCount     = 0;
    OS_MutSemGive(DCE_AppData.Mutex);

    CFE_EVS_ResetAllFilters();
    CFE_EVS_SendEvent(DCE_RESET_INF_EID, CFE_EVS_EventType_INFORMATION, "DCE: Counters and event filters reset");
}

void DCE_Enable(void)
{
    DCE_Config_t    cfg;
    void           *tbl = NULL;
    int32           status;
    int32           field;
    int32           supported;
    DCE_Proto_Gen_t gen;
    uint32          gap_us;
    bool            answered = false;
    unsigned        attempt;
    uint8           all_wheels;

    if (DCE_AppData.HkTlm.Enabled)
    {
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_ENABLE_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Enable failed, already enabled");
        return;
    }

    status = CFE_TBL_GetAddress(&tbl, DCE_AppData.TblHandle);
    if ((status != CFE_SUCCESS && status != CFE_TBL_INFO_UPDATED) || tbl == NULL)
    {
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_ENABLE_ERR_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Enable failed, no valid config table, RC=0x%08X", (unsigned int)status);
        return;
    }
    memcpy(&cfg, tbl, sizeof(cfg));
    CFE_TBL_ReleaseAddress(DCE_AppData.TblHandle);

    gen       = (cfg.Generation == 4u) ? DCE_PROTO_GEN4 : DCE_PROTO_GEN3;
    supported = DCE_Proto_Supported(gen);
    if (supported != DCE_PROTO_OK)
    {
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_ENABLE_ERR_EID, CFE_EVS_EventType_ERROR,
                          (supported == DCE_PROTO_ERR_UNAVAILABLE)
                              ? "DCE: Enable failed, protocol layer not built in (gen %u); fetch the dce-protocol submodule"
                              : "DCE: Enable failed, DCE generation %u not supported by this build",
                          (unsigned int)cfg.Generation);
        return;
    }
    field = DCE_Wheels_ValidateConfig(&cfg, DCE_Proto_MaxSpeedRpm(gen), DCE_Proto_MaxTorqueNm(gen));
    if (field != 0)
    {
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_ENABLE_ERR_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Enable failed, config table field %d out of range", (int)field);
        return;
    }

    all_wheels = (uint8)((1u << cfg.NumWheels) - 1u);
    if ((DCE_Proto_SingleWheelMask(gen, DCE_PROTO_CMD_SPEED) & all_wheels) != all_wheels)
    {
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_ENABLE_ERR_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Enable failed, gen %u cannot command each of %u wheels' speed on its own",
                          (unsigned int)cfg.Generation, (unsigned int)cfg.NumWheels);
        return;
    }

    DCE_AppData.Uart.deviceString  = DCE_CFG_DEVICE_STRING;
    DCE_AppData.Uart.handle        = DCE_CFG_HANDLE;
    DCE_AppData.Uart.isOpen        = PORT_CLOSED;
    DCE_AppData.Uart.baud          = DCE_Proto_BaudRate(gen);
    DCE_AppData.Uart.access_option = uart_access_flag_RDWR;
    status                         = uart_init_port(&DCE_AppData.Uart);
    if (status != OS_SUCCESS)
    {
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_ENABLE_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Enable failed, cannot open %s, RC=%d",
                          DCE_CFG_DEVICE_STRING, (int)status);
        return;
    }

    DCE_AppData.Gen = gen;
    DCE_Proto_DecoderInit(&DCE_AppData.Decoder, gen);
    DCE_LinkResetCounters();
    gap_us                  = DCE_Proto_MinGapUs(gen);
    DCE_AppData.GapMs       = (gap_us + 999u) / 1000u;
    DCE_AppData.PeriodMs    = 1000u / cfg.PollHz;
    DCE_AppData.FirstCycle  = true;
    DCE_AppData.LastCycleMs = 0;

    for (attempt = 0; attempt < DCE_PING_ATTEMPTS && !answered; attempt++)
    {
        answered = DCE_Ping(cfg.ReplyTimeoutMs);
    }
    if (!answered)
    {
        uart_close_port(&DCE_AppData.Uart);
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_ENABLE_ERR_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Enable failed, no answer from the DCE on %s after %d tries", DCE_CFG_DEVICE_STRING,
                          DCE_PING_ATTEMPTS);
        return;
    }

    OS_MutSemTake(DCE_AppData.Mutex);
    DCE_LinkSnapshot();
    {
        bool safe = DCE_AppData.HkTlm.SafeInhibit != 0u;

        DCE_Wheels_Init(&DCE_AppData.Wheels, &cfg, DCE_Proto_SingleWheelMask(gen, DCE_PROTO_CMD_MODE),
                        DCE_Proto_SingleWheelMask(gen, DCE_PROTO_CMD_TORQUE));
        DCE_Wheels_SetSafe(&DCE_AppData.Wheels, safe);
        DCE_Wheels_LinkStart(&DCE_AppData.Wheels, DCE_NowMs());
    }
    OS_MutSemGive(DCE_AppData.Mutex);

    if (DCE_StartLinkTask() != CFE_SUCCESS)
    {
        uart_close_port(&DCE_AppData.Uart);
        DCE_AppData.HkTlm.CommandErrorCount++;
        return;
    }

    DCE_AppData.HkTlm.Enabled    = 1;
    DCE_AppData.HkTlm.Generation = cfg.Generation;
    DCE_AppData.HkTlm.NumWheels  = cfg.NumWheels;
    DCE_AppData.HkTlm.Source     = DCE_SOURCE_ARG_NONE;
    DCE_AppData.HkTlm.CommandCount++;
    CFE_EVS_SendEvent(DCE_ENABLE_INF_EID, CFE_EVS_EventType_INFORMATION,
                      "DCE: Enabled, gen %u, %u wheels, %u Hz on %s; wheels idle until a source is set",
                      (unsigned int)cfg.Generation, (unsigned int)cfg.NumWheels, (unsigned int)cfg.PollHz,
                      DCE_CFG_DEVICE_STRING);
}

void DCE_Disable(void)
{
    /* The link task idles every wheel before it exits. */
    DCE_StopLinkTask();
    uart_close_port(&DCE_AppData.Uart);

    OS_MutSemTake(DCE_AppData.Mutex);
    DCE_Wheels_SetSource(&DCE_AppData.Wheels, DCE_SOURCE_NONE, DCE_NowMs());
    DCE_AppData.Wheels.LinkStarted = false;
    OS_MutSemGive(DCE_AppData.Mutex);

    DCE_AppData.HkTlm.Enabled = 0;
    DCE_AppData.HkTlm.Source  = DCE_SOURCE_ARG_NONE;
    CFE_EVS_SendEvent(DCE_DISABLE_INF_EID, CFE_EVS_EventType_INFORMATION, "DCE: Disabled; wheels commanded idle");
}

int32 DCE_VerifyCmdLength(CFE_MSG_Message_t *msg, size_t expected_length)
{
    CFE_SB_MsgId_t    msg_id = CFE_SB_INVALID_MSG_ID;
    CFE_MSG_FcnCode_t cc     = 0;
    size_t            actual = 0;

    CFE_MSG_GetSize(msg, &actual);
    if (actual != expected_length)
    {
        CFE_MSG_GetMsgId(msg, &msg_id);
        CFE_MSG_GetFcnCode(msg, &cc);
        DCE_AppData.HkTlm.CommandErrorCount++;
        CFE_EVS_SendEvent(DCE_LEN_ERR_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Invalid length, MID = 0x%X, CC = %u, Len = %u, Expected = %u",
                          (unsigned int)CFE_SB_MsgIdToValue(msg_id), (unsigned int)cc, (unsigned int)actual,
                          (unsigned int)expected_length);
        return OS_ERROR;
    }
    return OS_SUCCESS;
}
