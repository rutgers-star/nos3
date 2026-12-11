/*******************************************************************************
** File: dce_link.c
**
** Purpose:
**   DCE serial link. A child task runs one cycle per poll period:
**     1. advance the wheel logic and send at most one wheel write
**     2. after the DCE's minimum request gap, read the telemetry block
**     3. publish DCE_WHEEL_TLM
**   On stop it commands every wheel idle before exiting.
**
*******************************************************************************/
#include <string.h>

#include "dce_app.h"

uint32 DCE_NowMs(void)
{
    OS_time_t now;

    CFE_PSP_GetTime(&now);
    return (uint32)OS_TimeGetTotalMilliseconds(now);
}

/* Delay that still advances when OS_TaskDelay is asked for 0 ms. */
static void DCE_DelayMs(uint32 ms)
{
    OS_TaskDelay(ms > 0u ? ms : 1u);
}

int32 DCE_SendRequest(const uint8 *buf, int32 len)
{
    int32 written;

    if (len <= 0)
    {
        DCE_AppData.Link.EncodeErrors++;
        CFE_EVS_SendEvent(DCE_ENCODE_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Request encode failed, RC=%d",
                          (int)len);
        return OS_ERROR;
    }
    written = uart_write_port(&DCE_AppData.Uart, (uint8_t *)buf, (uint32)len);
    if (written != len)
    {
        DCE_AppData.Link.WriteErrors++;
        CFE_EVS_SendEvent(DCE_LINK_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Serial write failed, wrote %d of %d",
                          (int)written, (int)len);
        return OS_ERROR;
    }
    DCE_AppData.Link.Writes++;
    return OS_SUCCESS;
}

/*
** Collect one reply for the read the decoder is armed for. Returns
** DCE_PROTO_REPLY_READY, a negative DCE_PROTO_ERR_* code, or OS_ERROR_TIMEOUT.
*/
int32 DCE_ReadReply(uint32 timeout_ms, DCE_Proto_Reply_t *reply)
{
    uint32 start = DCE_NowMs();
    int32  avail;
    int32  got;
    size_t off;
    size_t used;
    int32  rc;

    for (;;)
    {
        avail = uart_bytes_available(&DCE_AppData.Uart);
        if (avail > 0)
        {
            if (avail > (int32)sizeof(DCE_AppData.RxBuf))
            {
                avail = (int32)sizeof(DCE_AppData.RxBuf);
            }
            got = uart_read_port(&DCE_AppData.Uart, DCE_AppData.RxBuf, (uint32)avail);
            off = 0;
            while (got > 0 && off < (size_t)got)
            {
                used = 0;
                rc   = DCE_Proto_DecoderFeed(&DCE_AppData.Decoder, &DCE_AppData.RxBuf[off], (size_t)got - off, &used,
                                             reply);
                off += used;
                if (rc != DCE_PROTO_NEED_MORE)
                {
                    /* Bytes after a reply are stale; the flush before the next read drops them. */
                    return rc;
                }
                if (used == 0u)
                {
                    break;
                }
            }
        }
        if ((uint32)(DCE_NowMs() - start) >= timeout_ms)
        {
            DCE_Proto_DecoderAbort(&DCE_AppData.Decoder);
            return OS_ERROR_TIMEOUT;
        }
        DCE_DelayMs(1);
    }
}

/* Copy the link counters for housekeeping. Caller holds the mutex. */
void DCE_LinkSnapshot(void)
{
    DCE_AppData.Link.BadCheck        = DCE_AppData.Decoder.bad_check;
    DCE_AppData.Link.BadFrame        = DCE_AppData.Decoder.bad_frame;
    DCE_AppData.Link.UnexpectedBytes = DCE_AppData.Decoder.unexpected;
    DCE_AppData.LinkSnap             = DCE_AppData.Link;
}

/* Zero the link counters. Only the task running the link calls this. */
void DCE_LinkResetCounters(void)
{
    memset(&DCE_AppData.Link, 0, sizeof(DCE_AppData.Link));
    DCE_AppData.Decoder.bad_check  = 0;
    DCE_AppData.Decoder.bad_frame  = 0;
    DCE_AppData.Decoder.unexpected = 0;
}

bool DCE_Ping(uint32 timeout_ms)
{
    DCE_Proto_Reply_t reply;
    int32             len;

    uart_flush(&DCE_AppData.Uart);
    len = DCE_Proto_EncodeRead(DCE_AppData.Gen, DCE_PROTO_READ_PING, &DCE_AppData.Decoder, DCE_AppData.TxBuf,
                               sizeof(DCE_AppData.TxBuf));
    if (DCE_SendRequest(DCE_AppData.TxBuf, len) != OS_SUCCESS)
    {
        DCE_Proto_DecoderAbort(&DCE_AppData.Decoder);
        return false;
    }
    memset(&reply, 0, sizeof(reply));
    DCE_AppData.Link.Reads++;
    if (DCE_ReadReply(timeout_ms, &reply) == DCE_PROTO_REPLY_READY && reply.kind == DCE_PROTO_READ_PING &&
        reply.ping_ok)
    {
        DCE_AppData.Link.RepliesOk++;
        DCE_DelayMs(DCE_AppData.GapMs);
        return true;
    }
    DCE_DelayMs(DCE_AppData.GapMs);
    return false;
}

static int32 DCE_EncodeAction(const DCE_Action_t *act)
{
    switch (act->Kind)
    {
        case DCE_ACT_MODE:
            return DCE_Proto_EncodeWheelMode(DCE_AppData.Gen, act->Wheel, act->Mode, DCE_AppData.TxBuf,
                                             sizeof(DCE_AppData.TxBuf));
        case DCE_ACT_SPEED:
            return DCE_Proto_EncodeWheelSpeed(DCE_AppData.Gen, act->Wheel, act->Value, DCE_AppData.TxBuf,
                                              sizeof(DCE_AppData.TxBuf));
        case DCE_ACT_TORQUE:
            return DCE_Proto_EncodeWheelTorque(DCE_AppData.Gen, act->Wheel, act->Value, DCE_AppData.TxBuf,
                                               sizeof(DCE_AppData.TxBuf));
        case DCE_ACT_NONE:
        default:
            return 0;
    }
}

static void DCE_ReportEvents(uint32 events)
{
    unsigned i;
    uint8    faults[DCE_WHEELS_MAX];

    if ((events & DCE_WEV_FAULT_LATCHED) != 0u)
    {
        OS_MutSemTake(DCE_AppData.Mutex);
        memcpy(faults, DCE_AppData.Wheels.Fault, sizeof(faults));
        OS_MutSemGive(DCE_AppData.Mutex);
        for (i = 0; i < DCE_WHEELS_MAX; i++)
        {
            if (faults[i] != 0u)
            {
                CFE_EVS_SendEvent(DCE_FAULT_ERR_EID, CFE_EVS_EventType_ERROR,
                                  "DCE: Wheel %u fault latched (0x%02X: 1 overspeed, 2 motor, 4 link); wheel idled",
                                  i + 1u, (unsigned int)faults[i]);
            }
        }
    }
    if ((events & DCE_WEV_CTRL_TIMEOUT) != 0u)
    {
        CFE_EVS_SendEvent(DCE_CTRL_TIMEOUT_EID, CFE_EVS_EventType_ERROR,
                          "DCE: No controller speed request in time; holding measured speeds");
    }
    if ((events & DCE_WEV_TORQUE_TEST_END) != 0u)
    {
        CFE_EVS_SendEvent(DCE_TORQUE_END_INF_EID, CFE_EVS_EventType_INFORMATION,
                          "DCE: Torque test ended; holding measured speed");
    }
    if ((events & DCE_WEV_MODE_BLOCKED) != 0u)
    {
        CFE_EVS_SendEvent(DCE_MODE_BLOCKED_EID, CFE_EVS_EventType_ERROR,
                          "DCE: A wheel needs EXTERNAL but this DCE cannot switch it alone while other wheels "
                          "are idle; it stays idle (see DCE_WHEEL_TLM OpMode)");
    }
    if ((events & DCE_WEV_LAYOUT_BAD) != 0u)
    {
        DCE_AppData.Link.LayoutBad++;
        CFE_EVS_SendEvent(DCE_LAYOUT_ERR_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Telemetry layout not recognized; reply ignored");
    }
}

static void DCE_PublishWheelTlm(uint32 now, bool reply_ok)
{
    DCE_Wheel_tlm_t    *t = &DCE_AppData.WheelTlm;
    const DCE_Wheels_t *w = &DCE_AppData.Wheels;
    unsigned            i;

    OS_MutSemTake(DCE_AppData.Mutex);
    t->Cycle     = DCE_AppData.Link.LinkCycles;
    t->ObcMs     = now;
    t->DceTimeUs = w->Tlm.dce_time_us;
    t->Source    = w->Source;
    t->ReplyOk   = reply_ok ? 1u : 0u;
    for (i = 0; i < DCE_MSG_WHEELS; i++)
    {
        t->Setpt[i]        = w->Setpt[i];
        t->OpMode[i]       = (uint8)w->Tlm.op_mode[i];
        t->CtrlMode[i]     = (uint8)w->Tlm.ctrl_mode[i];
        t->MotorFault[i]   = w->Tlm.motor_fault[i];
        t->FaultLatched[i] = w->Fault[i];
        t->MeasRpm[i]      = w->Tlm.meas_speed_rpm[i];
        t->CmdRpm[i]       = w->CmdRpm[i];
        t->TargetRpm[i]    = w->TargetRpm[i];
        t->DceCmdRpm[i]    = w->Tlm.cmd_speed_rpm[i];
        t->TorqueCmdNm[i]  = w->Tlm.cmd_torque_nm[i];
        t->CurrentA[i]     = w->Tlm.current_a[i];
        t->MotorTempC[i]   = w->Tlm.motor_temp_c[i];
    }
    t->MotorBusV                = w->Tlm.motor_bus_v;
    DCE_AppData.Link.LastReplyOk = t->ReplyOk;
    DCE_LinkSnapshot();
    CFE_SB_TimeStampMsg(CFE_MSG_PTR(t->TlmHeader));
    CFE_SB_TransmitMsg(CFE_MSG_PTR(t->TlmHeader), true);
    OS_MutSemGive(DCE_AppData.Mutex);
}

void DCE_LinkCycle(void)
{
    DCE_Action_t      act;
    DCE_Proto_Reply_t reply;
    uint32            now;
    uint32            events;
    uint32            reply_timeout;
    float             dt_s;
    int32             len;
    int32             rc;
    bool              reply_ok = false;

    now  = DCE_NowMs();
    dt_s = DCE_AppData.FirstCycle ? 0.0f : (float)(uint32)(now - DCE_AppData.LastCycleMs) * 0.001f;
    DCE_AppData.FirstCycle  = false;
    DCE_AppData.LastCycleMs = now;

    OS_MutSemTake(DCE_AppData.Mutex);
    if (DCE_AppData.LinkResetReq)
    {
        DCE_LinkResetCounters();
        DCE_AppData.LinkResetReq = false;
    }
    events        = DCE_Wheels_Step(&DCE_AppData.Wheels, now, dt_s, &act);
    reply_timeout = DCE_AppData.Wheels.Cfg.ReplyTimeoutMs;
    OS_MutSemGive(DCE_AppData.Mutex);
    DCE_AppData.Link.LinkCycles++;
    DCE_ReportEvents(events);

    /* 1. Wheel write. The DCE does not answer writes. */
    if (act.Kind != DCE_ACT_NONE)
    {
        len = DCE_EncodeAction(&act);
        if (DCE_SendRequest(DCE_AppData.TxBuf, len) == OS_SUCCESS)
        {
            DCE_DelayMs(DCE_AppData.GapMs);
        }
    }

    /* 2. Telemetry read */
    uart_flush(&DCE_AppData.Uart);
    len = DCE_Proto_EncodeRead(DCE_AppData.Gen, DCE_PROTO_READ_TLM, &DCE_AppData.Decoder, DCE_AppData.TxBuf,
                               sizeof(DCE_AppData.TxBuf));
    if (DCE_SendRequest(DCE_AppData.TxBuf, len) == OS_SUCCESS)
    {
        DCE_AppData.Link.Reads++;
        memset(&reply, 0, sizeof(reply));
        rc = DCE_ReadReply(reply_timeout, &reply);
        if (rc == DCE_PROTO_REPLY_READY && reply.kind == DCE_PROTO_READ_TLM)
        {
            now = DCE_NowMs();
            OS_MutSemTake(DCE_AppData.Mutex);
            events = DCE_Wheels_OnTlm(&DCE_AppData.Wheels, &reply.tlm, now);
            OS_MutSemGive(DCE_AppData.Mutex);
            reply_ok = (events & DCE_WEV_LAYOUT_BAD) == 0u;
            if (reply_ok)
            {
                DCE_AppData.Link.RepliesOk++;
            }
            DCE_ReportEvents(events);
        }
        else if (rc == OS_ERROR_TIMEOUT)
        {
            DCE_AppData.Link.ReplyTimeouts++;
            CFE_EVS_SendEvent(DCE_LINK_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: No telemetry reply within %u ms",
                              (unsigned int)reply_timeout);
        }
        else
        {
            /* Check and framing errors are counted by the decoder. */
            CFE_EVS_SendEvent(DCE_LINK_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Bad telemetry reply, RC=%d", (int)rc);
        }
        DCE_DelayMs(DCE_AppData.GapMs);
    }
    else
    {
        DCE_Proto_DecoderAbort(&DCE_AppData.Decoder);
    }

    /* 3. Telemetry */
    DCE_PublishWheelTlm(DCE_NowMs(), reply_ok);
}

void DCE_LinkTask(void)
{
    uint32 start;
    uint32 spent;
    int32  len;

    while (atomic_load(&DCE_AppData.LinkRun))
    {
        start = DCE_NowMs();
        CFE_ES_PerfLogEntry(DCE_LINK_PERF_ID);
        DCE_LinkCycle();
        CFE_ES_PerfLogExit(DCE_LINK_PERF_ID);

        spent = (uint32)(DCE_NowMs() - start);
        if (spent < DCE_AppData.PeriodMs)
        {
            DCE_DelayMs(DCE_AppData.PeriodMs - spent);
        }
    }

    /* Leave every wheel idle rather than count on the DCE to stop on its own. */
    len = DCE_Proto_EncodeWheelMode(DCE_AppData.Gen, 0u, DCE_PROTO_WHEEL_IDLE, DCE_AppData.TxBuf,
                                    sizeof(DCE_AppData.TxBuf));
    DCE_SendRequest(DCE_AppData.TxBuf, len);
    DCE_DelayMs(DCE_AppData.GapMs);

    OS_BinSemGive(DCE_AppData.LinkExitSem);
    CFE_ES_ExitChildTask();
}

int32 DCE_StartLinkTask(void)
{
    int32 status;

    atomic_store(&DCE_AppData.LinkRun, true);
    status = CFE_ES_CreateChildTask(&DCE_AppData.LinkTaskId, DCE_LINK_TASK_NAME, DCE_LinkTask, 0, DCE_LINK_TASK_STACK,
                                    DCE_LINK_TASK_PRIORITY, 0);
    if (status != CFE_SUCCESS)
    {
        atomic_store(&DCE_AppData.LinkRun, false);
        CFE_EVS_SendEvent(DCE_TASK_ERR_EID, CFE_EVS_EventType_ERROR, "DCE: Error creating link task, RC=0x%08X",
                          (unsigned int)status);
    }
    return status;
}

void DCE_StopLinkTask(void)
{
    int32 status;
    int32 len;

    atomic_store(&DCE_AppData.LinkRun, false);
    status = OS_BinSemTimedWait(DCE_AppData.LinkExitSem, DCE_LINK_STOP_MS);
    if (status != OS_SUCCESS)
    {
        CFE_EVS_SendEvent(DCE_TASK_ERR_EID, CFE_EVS_EventType_ERROR,
                          "DCE: Link task did not stop within %d ms, RC=%d; deleting it and idling the wheels here",
                          DCE_LINK_STOP_MS, (int)status);
        CFE_ES_DeleteChildTask(DCE_AppData.LinkTaskId);
        len = DCE_Proto_EncodeWheelMode(DCE_AppData.Gen, 0u, DCE_PROTO_WHEEL_IDLE, DCE_AppData.TxBuf,
                                        sizeof(DCE_AppData.TxBuf));
        DCE_SendRequest(DCE_AppData.TxBuf, len);
        return;
    }
    /* A task that already ran CFE_ES_ExitChildTask has no record left; an error here is expected. */
    CFE_ES_DeleteChildTask(DCE_AppData.LinkTaskId);
}
