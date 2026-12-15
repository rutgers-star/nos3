/*******************************************************************************
** File: coveragetest_dce_app.c
**
** Purpose:
**   Tests for the DCE app main task and serial link (src/dce_app.c,
**   src/dce_link.c) against stubbed cFE, OSAL, UART and protocol layer.
**   The wheel logic (dce_wheels.c) is real and has its own test.
**
**   A fake millisecond clock drives CFE_PSP_GetTime and advances on
**   OS_TaskDelay, so timeouts run deterministically.
**
*******************************************************************************/
#include <stddef.h>
#include <string.h>

#include "utassert.h"
#include "uttest.h"
#include "utstubs.h"

#include "dce_app.h"

/* ---------------------------------------------------------------- fakes */

static uint32    FakeMs;
static OS_time_t FakeTime;

static int32 Hook_GetTime(void *UserObj, int32 StubRetcode, uint32 CallCount, const UT_StubContext_t *Context)
{
    FakeTime = OS_TimeFromTotalMilliseconds((int64)FakeMs);
    UT_SetDataBuffer(UT_KEY(CFE_PSP_GetTime), &FakeTime, sizeof(FakeTime), false);
    return StubRetcode;
}

static int32 Hook_TaskDelay(void *UserObj, int32 StubRetcode, uint32 CallCount, const UT_StubContext_t *Context)
{
    FakeMs += UT_Hook_GetArgValueByName(Context, "millisecond", uint32);
    return StubRetcode;
}

/* Writes succeed in full unless a test forces a return code. */
static void Handler_UartWrite(void *UserObj, UT_EntryKey_t FuncKey, const UT_StubContext_t *Context)
{
    int32 status;

    if (!UT_Stub_GetInt32StatusCode(Context, &status))
    {
        status = (int32)UT_Hook_GetArgValueByName(Context, "numBytes", uint32_t);
    }
    UT_Stub_SetReturnValue(FuncKey, status);
}

/* Bytes asked of the last uart_read_port */
static uint32 ReadAsked;

static int32 Hook_UartRead(void *UserObj, int32 StubRetcode, uint32 CallCount, const UT_StubContext_t *Context)
{
    ReadAsked = UT_Hook_GetArgValueByName(Context, "numBytes", uint32_t);
    return StubRetcode;
}

/* Events sent, in order */
#define MAX_EVENTS 64
static uint16 Events[MAX_EVENTS];
static uint32 EventCount;

static int32 Hook_Event(void *UserObj, int32 StubRetcode, uint32 CallCount, const UT_StubContext_t *Context)
{
    if (EventCount < MAX_EVENTS)
    {
        Events[EventCount] = UT_Hook_GetArgValueByName(Context, "EventID", uint16);
    }
    EventCount++;
    return StubRetcode;
}

static uint32 EventsWithId(uint16 eid)
{
    uint32 i;
    uint32 n = 0;

    for (i = 0; i < EventCount && i < MAX_EVENTS; i++)
    {
        if (Events[i] == eid)
        {
            n++;
        }
    }
    return n;
}

/* Message header fields the app reads */
static CFE_SB_MsgId_t    MsgId;
static CFE_MSG_FcnCode_t FcnCode;
static CFE_MSG_Size_t    MsgSize;

static void Handler_GetMsgId(void *UserObj, UT_EntryKey_t FuncKey, const UT_StubContext_t *Context)
{
    *UT_Hook_GetArgValueByName(Context, "MsgId", CFE_SB_MsgId_t *) = MsgId;
}

static void Handler_GetFcnCode(void *UserObj, UT_EntryKey_t FuncKey, const UT_StubContext_t *Context)
{
    *UT_Hook_GetArgValueByName(Context, "FcnCode", CFE_MSG_FcnCode_t *) = FcnCode;
}

static void Handler_GetSize(void *UserObj, UT_EntryKey_t FuncKey, const UT_StubContext_t *Context)
{
    *UT_Hook_GetArgValueByName(Context, "Size", CFE_MSG_Size_t *) = MsgSize;
}

static void SetMsg(void *msg, CFE_SB_MsgId_Atom_t mid, CFE_MSG_FcnCode_t cc, size_t size)
{
    MsgId              = CFE_SB_ValueToMsgId(mid);
    FcnCode            = cc;
    MsgSize            = size;
    DCE_AppData.MsgPtr = (CFE_MSG_Message_t *)msg;
}

/* The decoder's next answer */
typedef struct
{
    int32             Rc;
    bool              Consume;
    DCE_Proto_Reply_t Reply;
} FeedPlan_t;

static FeedPlan_t Feed;

static void Handler_Feed(void *UserObj, UT_EntryKey_t FuncKey, const UT_StubContext_t *Context)
{
    size_t             len      = UT_Hook_GetArgValueByName(Context, "len", size_t);
    size_t            *consumed = UT_Hook_GetArgValueByName(Context, "consumed", size_t *);
    DCE_Proto_Reply_t *out      = UT_Hook_GetArgValueByName(Context, "out", DCE_Proto_Reply_t *);

    *consumed = Feed.Consume ? len : 0u;
    if (Feed.Rc == DCE_PROTO_REPLY_READY)
    {
        *out = Feed.Reply;
    }
    UT_Stub_SetReturnValue(FuncKey, Feed.Rc);
}

static void PlanPing(void)
{
    memset(&Feed, 0, sizeof(Feed));
    Feed.Rc            = DCE_PROTO_REPLY_READY;
    Feed.Consume       = true;
    Feed.Reply.kind    = DCE_PROTO_READ_PING;
    Feed.Reply.ping_ok = true;
}

static void PlanTlm(DCE_Proto_OpMode_t mode, float rpm)
{
    unsigned i;

    memset(&Feed, 0, sizeof(Feed));
    Feed.Rc         = DCE_PROTO_REPLY_READY;
    Feed.Consume    = true;
    Feed.Reply.kind = DCE_PROTO_READ_TLM;
    for (i = 0; i < DCE_PROTO_MAX_WHEELS; i++)
    {
        Feed.Reply.tlm.op_mode[i]        = mode;
        Feed.Reply.tlm.meas_speed_rpm[i] = rpm;
    }
    Feed.Reply.tlm.layout_ok = true;
}

static void PlanSilence(void)
{
    memset(&Feed, 0, sizeof(Feed));
    Feed.Rc      = DCE_PROTO_NEED_MORE;
    Feed.Consume = true;
}

/* Wheel mode requests encoded, in order */
#define MAX_MODES 16
static uint8  ModeWheel[MAX_MODES];
static uint32 ModeVal[MAX_MODES];
static uint32 ModeCount;

static void Handler_EncodeMode(void *UserObj, UT_EntryKey_t FuncKey, const UT_StubContext_t *Context)
{
    int32 status;

    if (ModeCount < MAX_MODES)
    {
        ModeWheel[ModeCount] = UT_Hook_GetArgValueByName(Context, "wheel", uint8_t);
        ModeVal[ModeCount]   = (uint32)UT_Hook_GetArgValueByName(Context, "mode", DCE_Proto_WheelMode_t);
    }
    ModeCount++;
    if (!UT_Stub_GetInt32StatusCode(Context, &status))
    {
        status = 9;
    }
    UT_Stub_SetReturnValue(FuncKey, status);
}

/* Last speed request encoded */
static uint8 SpeedWheel;
static float SpeedRpm[4];

static void Handler_EncodeSpeed(void *UserObj, UT_EntryKey_t FuncKey, const UT_StubContext_t *Context)
{
    const float *rpm = UT_Hook_GetArgValueByName(Context, "rpm", const float *);
    int32_t      len = 12;

    SpeedWheel = UT_Hook_GetArgValueByName(Context, "wheel", uint8_t);
    memcpy(SpeedRpm, rpm, sizeof(SpeedRpm));
    UT_Stub_SetReturnValue(FuncKey, len);
}

/* ---------------------------------------------------------------- config */

static DCE_Config_t TestCfg;
static void        *TestCfgPtr;

static void DefaultCfg(void)
{
    memset(&TestCfg, 0, sizeof(TestCfg));
    TestCfg.Generation       = 3;
    TestCfg.NumWheels        = 4;
    TestCfg.PollHz           = 20;
    TestCfg.CtrlTimeoutMs    = 500;
    TestCfg.LinkTimeoutMs    = 1000;
    TestCfg.ReplyTimeoutMs   = 60;
    TestCfg.ModeRetryMs      = 500;
    TestCfg.MaxTorqueTestSec = 30;
    TestCfg.MaxRpm           = 3000.0f;
    TestCfg.MaxRampRpmPerSec = 500.0f;
    TestCfg.OverspeedRpm     = 3500.0f;
    TestCfg.MaxTestTorqueNm  = 0.005f;
}

static void ProvideTable(void)
{
    TestCfgPtr = &TestCfg;
    UT_SetDataBuffer(UT_KEY(CFE_TBL_GetAddress), &TestCfgPtr, sizeof(TestCfgPtr), false);
}

/* ---------------------------------------------------------------- setup */

static void Setup(void)
{
    UT_ResetState(0);
    memset(&DCE_AppData, 0, sizeof(DCE_AppData));

    FakeMs     = 100000u;
    EventCount = 0;
    ModeCount  = 0;
    SpeedWheel = 0xFF;
    memset(SpeedRpm, 0, sizeof(SpeedRpm));
    DefaultCfg();
    PlanSilence();

    UT_SetHookFunction(UT_KEY(CFE_PSP_GetTime), Hook_GetTime, NULL);
    UT_SetHookFunction(UT_KEY(OS_TaskDelay), Hook_TaskDelay, NULL);
    UT_SetHookFunction(UT_KEY(CFE_EVS_SendEvent), Hook_Event, NULL);
    UT_SetHookFunction(UT_KEY(uart_read_port), Hook_UartRead, NULL);
    UT_SetHandlerFunction(UT_KEY(uart_write_port), Handler_UartWrite, NULL);
    UT_SetHandlerFunction(UT_KEY(CFE_MSG_GetMsgId), Handler_GetMsgId, NULL);
    UT_SetHandlerFunction(UT_KEY(CFE_MSG_GetFcnCode), Handler_GetFcnCode, NULL);
    UT_SetHandlerFunction(UT_KEY(CFE_MSG_GetSize), Handler_GetSize, NULL);
    UT_SetHandlerFunction(UT_KEY(DCE_Proto_DecoderFeed), Handler_Feed, NULL);
    UT_SetHandlerFunction(UT_KEY(DCE_Proto_EncodeWheelMode), Handler_EncodeMode, NULL);
    UT_SetHandlerFunction(UT_KEY(DCE_Proto_EncodeWheelSpeed), Handler_EncodeSpeed, NULL);

    /* A present protocol layer. The link values are arbitrary test numbers, not a real DCE's. */
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_Supported), DCE_PROTO_OK);
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_BaudRate), 57600);
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_MinGapUs), 3500);
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_EncodeRead), 5);
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_EncodeWheelTorque), 14);
    UT_SetDefaultReturnValue(UT_KEY(uart_bytes_available), 8);
    UT_SetDefaultReturnValue(UT_KEY(uart_read_port), 8);
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_SingleWheelMask), 0x0F);
}

static void Teardown(void) {}

/* Run ENABLE with a DCE that answers. */
static void EnableOk(void)
{
    DCE_NoArgs_cmd_t cmd;

    ProvideTable();
    PlanPing();
    SetMsg(&cmd, DCE_CMD_MID, DCE_ENABLE_CC, sizeof(cmd));
    DCE_ProcessCommandPacket();
}

static int32 SendSetSource(uint8 source)
{
    DCE_SetSource_cmd_t cmd;
    uint8               errors = DCE_AppData.HkTlm.CommandErrorCount;

    memset(&cmd, 0, sizeof(cmd));
    cmd.Source = source;
    SetMsg(&cmd, DCE_CMD_MID, DCE_SET_SOURCE_CC, sizeof(cmd));
    DCE_ProcessCommandPacket();
    return (DCE_AppData.HkTlm.CommandErrorCount == errors) ? 0 : -1;
}

/* ---------------------------------------------------------------- init and main */

static void Test_AppInit_Success(void)
{
    UtAssert_INT32_EQ(DCE_AppInit(), CFE_SUCCESS);
    UtAssert_STUB_COUNT(CFE_SB_Subscribe, 4);
    UtAssert_STUB_COUNT(CFE_TBL_Register, 1);
    UtAssert_STUB_COUNT(CFE_TBL_Load, 1);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.ProtoAvailable, 1);
    /* Until MGR reports a mode the wheels stay inhibited */
    UtAssert_BOOL_TRUE(DCE_AppData.Wheels.SafeInhibit);
    UtAssert_UINT32_EQ(EventsWithId(DCE_STARTUP_INF_EID), 1);
}

static void Test_AppInit_ProtocolAbsent(void)
{
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_Supported), DCE_PROTO_ERR_UNAVAILABLE);
    UtAssert_INT32_EQ(DCE_AppInit(), CFE_SUCCESS);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.ProtoAvailable, 0);
}

static void Test_AppInit_Failures(void)
{
    UT_SetDeferredRetcode(UT_KEY(CFE_EVS_Register), 1, -1);
    UtAssert_INT32_EQ(DCE_AppInit(), -1);

    UT_SetDeferredRetcode(UT_KEY(CFE_SB_CreatePipe), 1, -2);
    UtAssert_INT32_EQ(DCE_AppInit(), -2);

    UT_SetDeferredRetcode(UT_KEY(CFE_SB_Subscribe), 3, -3);
    UtAssert_INT32_EQ(DCE_AppInit(), -3);

    UT_SetDeferredRetcode(UT_KEY(OS_MutSemCreate), 1, OS_ERROR);
    UtAssert_INT32_EQ(DCE_AppInit(), OS_ERROR);

    UT_SetDeferredRetcode(UT_KEY(OS_BinSemCreate), 1, OS_ERROR);
    UtAssert_INT32_EQ(DCE_AppInit(), OS_ERROR);

    UT_SetDeferredRetcode(UT_KEY(CFE_TBL_Register), 1, -4);
    UtAssert_INT32_EQ(DCE_AppInit(), -4);

    /* A missing table file does not stop the app: the ground can load one */
    UT_SetDeferredRetcode(UT_KEY(CFE_TBL_Load), 1, -5);
    UtAssert_INT32_EQ(DCE_AppInit(), CFE_SUCCESS);
    UtAssert_UINT32_EQ(EventsWithId(DCE_TABLE_ERR_EID), 2); /* register failure above, then this load */
}

static void Test_AppMain_RunsAndExits(void)
{
    DCE_NoArgs_cmd_t  cmd;
    CFE_SB_Buffer_t  *buf = (CFE_SB_Buffer_t *)&cmd;

    UT_SetDeferredRetcode(UT_KEY(CFE_ES_RunLoop), 1, true);
    UT_SetDataBuffer(UT_KEY(CFE_SB_ReceiveBuffer), &buf, sizeof(buf), false);
    MsgId   = CFE_SB_ValueToMsgId(DCE_CMD_MID);
    FcnCode = DCE_NOOP_CC;
    MsgSize = sizeof(cmd);
    DCE_AppMain();
    UtAssert_UINT32_EQ(EventsWithId(DCE_NOOP_INF_EID), 1);
    UtAssert_STUB_COUNT(CFE_ES_ExitApp, 1);
    UtAssert_STUB_COUNT(uart_close_port, 0); /* never enabled */
}

static void Test_AppMain_InitFailAndPipeError(void)
{
    UT_SetDeferredRetcode(UT_KEY(CFE_EVS_Register), 1, -1);
    DCE_AppMain();
    UtAssert_STUB_COUNT(CFE_ES_ExitApp, 1);

    UT_ResetState(UT_KEY(CFE_ES_ExitApp));
    UT_SetDeferredRetcode(UT_KEY(CFE_ES_RunLoop), 1, true);
    UT_SetDeferredRetcode(UT_KEY(CFE_SB_ReceiveBuffer), 1, CFE_SB_PIPE_RD_ERR);
    DCE_AppMain();
    UtAssert_UINT32_EQ(EventsWithId(DCE_PIPE_ERR_EID), 1);
    UtAssert_UINT32_EQ(DCE_AppData.RunStatus, CFE_ES_RunStatus_APP_ERROR);
}

static void Test_AppMain_ExitIdlesWheels(void)
{
    DCE_NoArgs_cmd_t cmd;
    CFE_SB_Buffer_t *buf = (CFE_SB_Buffer_t *)&cmd;

    /* ENABLE arrives, then the run loop ends: the link is stopped and the port closed */
    UT_SetDeferredRetcode(UT_KEY(CFE_ES_RunLoop), 1, true);
    UT_SetDataBuffer(UT_KEY(CFE_SB_ReceiveBuffer), &buf, sizeof(buf), false);
    MsgId   = CFE_SB_ValueToMsgId(DCE_CMD_MID);
    FcnCode = DCE_ENABLE_CC;
    MsgSize = sizeof(cmd);
    ProvideTable();
    PlanPing();
    DCE_AppMain();
    UtAssert_UINT32_EQ(EventsWithId(DCE_ENABLE_INF_EID), 1);
    UtAssert_UINT32_EQ(EventsWithId(DCE_DISABLE_INF_EID), 1);
    UtAssert_STUB_COUNT(OS_BinSemTimedWait, 1);
    UtAssert_STUB_COUNT(uart_close_port, 1);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.Enabled, 0);
}

/* ---------------------------------------------------------------- table */

static void Test_TableValidate(void)
{
    UtAssert_INT32_EQ(DCE_TableValidate(&TestCfg), CFE_SUCCESS);
    TestCfg.NumWheels = 0;
    UtAssert_INT32_EQ(DCE_TableValidate(&TestCfg), -2);
    UtAssert_UINT32_EQ(EventsWithId(DCE_TABLE_ERR_EID), 1);
    DefaultCfg();
    TestCfg.Generation = 4;
    UtAssert_INT32_EQ(DCE_TableValidate(&TestCfg), CFE_SUCCESS);
}

/* ---------------------------------------------------------------- dispatch */

static void Test_Dispatch(void)
{
    DCE_NoArgs_cmd_t cmd;

    SetMsg(&cmd, 0x1FFF, 0, sizeof(cmd));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 1);
    UtAssert_UINT32_EQ(EventsWithId(DCE_PROCESS_CMD_ERR_EID), 1);

    SetMsg(&cmd, DCE_REQ_HK_MID, DCE_REQ_HK_TLM, sizeof(cmd));
    DCE_ProcessCommandPacket();
    UtAssert_STUB_COUNT(CFE_SB_TransmitMsg, 1);
    UtAssert_STUB_COUNT(CFE_TBL_Manage, 1);

    SetMsg(&cmd, DCE_REQ_HK_MID, 9, sizeof(cmd)); /* wrong code: ignored */
    DCE_ProcessCommandPacket();
    SetMsg(&cmd, DCE_REQ_HK_MID, DCE_REQ_HK_TLM, sizeof(cmd) + 1); /* wrong length */
    DCE_ProcessCommandPacket();
    UtAssert_STUB_COUNT(CFE_SB_TransmitMsg, 1);
    UtAssert_UINT32_EQ(EventsWithId(DCE_LEN_ERR_EID), 1);

    SetMsg(&cmd, DCE_CMD_MID, 99, sizeof(cmd));
    DCE_ProcessCommandPacket();
    UtAssert_UINT32_EQ(EventsWithId(DCE_CMD_ERR_EID), 1);
}

static void Test_Noop_Reset(void)
{
    DCE_NoArgs_cmd_t cmd;

    SetMsg(&cmd, DCE_CMD_MID, DCE_NOOP_CC, sizeof(cmd));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandCount, 1);
    SetMsg(&cmd, DCE_CMD_MID, DCE_NOOP_CC, 3);
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 1);

    /* Link idle: counters are zeroed here */
    DCE_AppData.Link.Writes     = 7;
    DCE_AppData.LinkSnap.Writes = 7;
    SetMsg(&cmd, DCE_CMD_MID, DCE_RESET_COUNTERS_CC, sizeof(cmd));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandCount, 0);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 0);
    UtAssert_UINT32_EQ(DCE_AppData.Link.Writes, 0);
    UtAssert_UINT32_EQ(DCE_AppData.LinkSnap.Writes, 0);
    UtAssert_STUB_COUNT(CFE_EVS_ResetAllFilters, 1);

    /* Link running: the link task is asked to zero its own counters */
    DCE_AppData.Link.Writes = 7;
    atomic_store(&DCE_AppData.LinkRun, true);
    DCE_ProcessCommandPacket();
    UtAssert_UINT32_EQ(DCE_AppData.Link.Writes, 7);
    UtAssert_BOOL_TRUE(DCE_AppData.LinkResetReq);

    SetMsg(&cmd, DCE_CMD_MID, DCE_RESET_COUNTERS_CC, 1);
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 1);
}

static void Test_Housekeeping(void)
{
    DCE_AppData.LinkSnap.Writes        = 11;
    DCE_AppData.LinkSnap.BadCheck      = 2;
    DCE_AppData.LinkSnap.LastReplyOk   = 1;
    DCE_AppData.Wheels.Fault[2]        = DCE_FAULT_MOTOR;
    DCE_AppData.Wheels.Source          = DCE_SOURCE_GROUND;
    DCE_AppData.Wheels.Tlm.cmd_reject_count = 4;
    DCE_ReportHousekeeping();
    UtAssert_UINT32_EQ(DCE_AppData.HkTlm.Writes, 11);
    UtAssert_UINT32_EQ(DCE_AppData.HkTlm.BadCheck, 2);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.LastReplyOk, 1);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.FaultLatched[2], DCE_FAULT_MOTOR);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.Source, DCE_SOURCE_GROUND);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.DceRejectCount, 4);
}

/* ---------------------------------------------------------------- enable / disable */

static void Test_Enable_Success(void)
{
    EnableOk();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.Enabled, 1);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandCount, 1);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.NumWheels, 4);
    UtAssert_UINT32_EQ(DCE_AppData.Uart.baud, 57600);
    UtAssert_UINT32_EQ(DCE_AppData.PeriodMs, 50);
    UtAssert_UINT32_EQ(DCE_AppData.GapMs, 4); /* rounded up from 3.5 ms */
    UtAssert_STUB_COUNT(CFE_ES_CreateChildTask, 1);
    UtAssert_BOOL_TRUE(atomic_load(&DCE_AppData.LinkRun));
    UtAssert_UINT32_EQ(EventsWithId(DCE_ENABLE_INF_EID), 1);
    /* Enabled means idle: no wheel request has gone out */
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Source, DCE_SOURCE_NONE);
    UtAssert_UINT32_EQ(ModeCount, 0);
    UtAssert_UINT32_EQ(DCE_AppData.LinkSnap.RepliesOk, 1); /* the ping */

    /* Again: already enabled */
    EnableOk();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 1);
}

static void Test_Enable_KeepsSafeInhibit(void)
{
    DCE_AppData.HkTlm.SafeInhibit = 1;
    EnableOk();
    UtAssert_BOOL_TRUE(DCE_AppData.Wheels.SafeInhibit);
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_GROUND), -1);
    UtAssert_UINT32_EQ(EventsWithId(DCE_WHEEL_CMD_ERR_EID), 1);
}

static void Test_Enable_Refusals(void)
{
    DCE_NoArgs_cmd_t cmd;

    SetMsg(&cmd, DCE_CMD_MID, DCE_ENABLE_CC, sizeof(cmd));

    /* No table */
    UT_SetDeferredRetcode(UT_KEY(CFE_TBL_GetAddress), 1, CFE_TBL_ERR_NEVER_LOADED);
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 1);

    /* Protocol layer absent */
    ProvideTable();
    UT_SetDeferredRetcode(UT_KEY(DCE_Proto_Supported), 1, DCE_PROTO_ERR_UNAVAILABLE);
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 2);

    /* Generation not supported */
    ProvideTable();
    UT_SetDeferredRetcode(UT_KEY(DCE_Proto_Supported), 1, DCE_PROTO_ERR_UNSUPPORTED);
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 3);

    /* Bad table contents */
    ProvideTable();
    TestCfg.PollHz = 0;
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 4);
    DefaultCfg();

    /* Single-wheel speed cannot reach every wheel */
    ProvideTable();
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_SingleWheelMask), 0x07);
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 5);
    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_SingleWheelMask), 0x0F);

    /* Port will not open */
    ProvideTable();
    UT_SetDeferredRetcode(UT_KEY(uart_init_port), 1, OS_ERROR);
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 6);

    UtAssert_STUB_COUNT(uart_init_port, 1);
    UtAssert_STUB_COUNT(CFE_ES_CreateChildTask, 0);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.Enabled, 0);
    UtAssert_UINT32_EQ(EventsWithId(DCE_ENABLE_ERR_EID), 6);
}

static void Test_Enable_NoAnswer(void)
{
    DCE_NoArgs_cmd_t cmd;
    uint32           start = FakeMs;

    ProvideTable();
    PlanSilence();
    SetMsg(&cmd, DCE_CMD_MID, DCE_ENABLE_CC, sizeof(cmd));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.Enabled, 0);
    UtAssert_STUB_COUNT(uart_close_port, 1);
    UtAssert_STUB_COUNT(DCE_Proto_DecoderAbort, DCE_PING_ATTEMPTS);
    UtAssert_STUB_COUNT(CFE_ES_CreateChildTask, 0);
    /* Each try waits the reply timeout plus the request gap */
    UtAssert_UINT32_GTEQ(FakeMs - start, DCE_PING_ATTEMPTS * (60u + 4u));
}

static void Test_Enable_TaskFails(void)
{
    UT_SetDeferredRetcode(UT_KEY(CFE_ES_CreateChildTask), 1, -1);
    EnableOk();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.Enabled, 0);
    UtAssert_BOOL_FALSE(atomic_load(&DCE_AppData.LinkRun));
    UtAssert_STUB_COUNT(uart_close_port, 1);
    UtAssert_UINT32_EQ(EventsWithId(DCE_TASK_ERR_EID), 1);
}

static void Test_Disable(void)
{
    DCE_NoArgs_cmd_t cmd;

    SetMsg(&cmd, DCE_CMD_MID, DCE_DISABLE_CC, sizeof(cmd));
    DCE_ProcessCommandPacket();
    UtAssert_UINT32_EQ(EventsWithId(DCE_DISABLE_ERR_EID), 1);

    EnableOk();
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_GROUND), 0);
    SetMsg(&cmd, DCE_CMD_MID, DCE_DISABLE_CC, sizeof(cmd));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.Enabled, 0);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Source, DCE_SOURCE_NONE);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Setpt[0], DCE_SETPT_IDLE);
    UtAssert_BOOL_FALSE(atomic_load(&DCE_AppData.LinkRun));
    UtAssert_STUB_COUNT(OS_BinSemTimedWait, 1);
    UtAssert_STUB_COUNT(uart_close_port, 1);
    UtAssert_UINT32_EQ(EventsWithId(DCE_DISABLE_INF_EID), 1);
}

static void Test_Disable_TaskStuck(void)
{
    EnableOk();
    ModeCount = 0;
    UT_SetDeferredRetcode(UT_KEY(OS_BinSemTimedWait), 1, OS_ERROR_TIMEOUT);
    DCE_Disable();
    /* The app idles every wheel itself */
    UtAssert_UINT32_EQ(ModeCount, 1);
    UtAssert_UINT8_EQ(ModeWheel[0], 0);
    UtAssert_UINT32_EQ(ModeVal[0], DCE_PROTO_WHEEL_IDLE);
    UtAssert_STUB_COUNT(CFE_ES_DeleteChildTask, 1);
    UtAssert_UINT32_EQ(EventsWithId(DCE_TASK_ERR_EID), 1);
}

/* ---------------------------------------------------------------- wheel commands */

static void Test_WheelCommands_NotEnabled(void)
{
    DCE_SetSource_cmd_t  src;
    DCE_SetSpeed_cmd_t   spd;
    DCE_HoldSpeed_cmd_t  hold;
    DCE_SetTorque_cmd_t  trq;
    DCE_WheelMask_cmd_t  mask;

    SetMsg(&src, DCE_CMD_MID, DCE_SET_SOURCE_CC, sizeof(src));
    DCE_ProcessCommandPacket();
    SetMsg(&spd, DCE_CMD_MID, DCE_SET_SPEED_CC, sizeof(spd));
    DCE_ProcessCommandPacket();
    SetMsg(&hold, DCE_CMD_MID, DCE_HOLD_SPEED_CC, sizeof(hold));
    DCE_ProcessCommandPacket();
    SetMsg(&trq, DCE_CMD_MID, DCE_SET_TORQUE_CC, sizeof(trq));
    DCE_ProcessCommandPacket();
    SetMsg(&mask, DCE_CMD_MID, DCE_IDLE_CC, sizeof(mask));
    DCE_ProcessCommandPacket();
    SetMsg(&mask, DCE_CMD_MID, DCE_CLEAR_FAULT_CC, sizeof(mask));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 6);
    UtAssert_UINT32_EQ(EventsWithId(DCE_WHEEL_CMD_ERR_EID), 6);

    /* Wrong lengths are caught before anything else */
    SetMsg(&src, DCE_CMD_MID, DCE_SET_SOURCE_CC, 1);
    DCE_ProcessCommandPacket();
    SetMsg(&spd, DCE_CMD_MID, DCE_SET_SPEED_CC, 1);
    DCE_ProcessCommandPacket();
    SetMsg(&hold, DCE_CMD_MID, DCE_HOLD_SPEED_CC, 1);
    DCE_ProcessCommandPacket();
    SetMsg(&trq, DCE_CMD_MID, DCE_SET_TORQUE_CC, 1);
    DCE_ProcessCommandPacket();
    SetMsg(&mask, DCE_CMD_MID, DCE_IDLE_CC, 1);
    DCE_ProcessCommandPacket();
    SetMsg(&mask, DCE_CMD_MID, DCE_CLEAR_FAULT_CC, 1);
    DCE_ProcessCommandPacket();
    SetMsg(&mask, DCE_CMD_MID, DCE_ENABLE_CC, 1);
    DCE_ProcessCommandPacket();
    SetMsg(&mask, DCE_CMD_MID, DCE_DISABLE_CC, 1);
    DCE_ProcessCommandPacket();
    UtAssert_UINT32_EQ(EventsWithId(DCE_LEN_ERR_EID), 8);
}

static void Test_WheelCommands_Ground(void)
{
    DCE_SetSpeed_cmd_t  spd;
    DCE_HoldSpeed_cmd_t hold;
    DCE_SetTorque_cmd_t trq;
    DCE_WheelMask_cmd_t mask;

    EnableOk();
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_GROUND), 0);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.Source, DCE_SOURCE_ARG_GROUND);

    memset(&spd, 0, sizeof(spd));
    spd.WheelMask = 0x1;
    spd.Rpm[0]    = 1000.0f;
    SetMsg(&spd, DCE_CMD_MID, DCE_SET_SPEED_CC, sizeof(spd));
    DCE_ProcessCommandPacket();
    UtAssert_True(DCE_AppData.Wheels.TargetRpm[0] > 999.0f, "SET_SPEED target");
    UtAssert_True(DCE_AppData.Wheels.RampRpmPerSec[0] > 499.0f, "SET_SPEED uses the table ramp");

    memset(&hold, 0, sizeof(hold));
    hold.WheelMask     = 0x2;
    hold.Rpm[1]        = -200.0f;
    hold.RampRpmPerSec = 50.0f;
    SetMsg(&hold, DCE_CMD_MID, DCE_HOLD_SPEED_CC, sizeof(hold));
    DCE_ProcessCommandPacket();
    UtAssert_True(DCE_AppData.Wheels.TargetRpm[1] < -199.0f, "HOLD_SPEED target");
    UtAssert_True(DCE_AppData.Wheels.RampRpmPerSec[1] < 51.0f, "HOLD_SPEED ramp");

    hold.Rpm[1] = 9000.0f;
    DCE_ProcessCommandPacket();
    UtAssert_UINT32_EQ(EventsWithId(DCE_WHEEL_CMD_ERR_EID), 1);

    memset(&trq, 0, sizeof(trq));
    trq.WheelMask        = 0x4;
    trq.DurationSec      = 5;
    trq.TorqueMilliNm[2] = 2.0f;
    SetMsg(&trq, DCE_CMD_MID, DCE_SET_TORQUE_CC, sizeof(trq));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Setpt[2], DCE_SETPT_TORQUE);
    UtAssert_True(DCE_AppData.Wheels.TorqueNm[2] > 0.0019f && DCE_AppData.Wheels.TorqueNm[2] < 0.0021f,
                  "mNm converted to Nm");

    memset(&mask, 0, sizeof(mask));
    mask.WheelMask = 0x8;
    SetMsg(&mask, DCE_CMD_MID, DCE_IDLE_CC, sizeof(mask));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Setpt[3], DCE_SETPT_IDLE);

    DCE_AppData.Wheels.Fault[3] = DCE_FAULT_MOTOR;
    SetMsg(&mask, DCE_CMD_MID, DCE_CLEAR_FAULT_CC, sizeof(mask));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Fault[3], 0);

    SetMsg(&mask, DCE_CMD_MID, DCE_RAW_PWM_CC, sizeof(DCE_RawPwm_cmd_t));
    DCE_ProcessCommandPacket();
    UtAssert_UINT32_EQ(EventsWithId(DCE_CMD_ERR_EID), 1);

    /* SET_SOURCE, SET_SPEED, HOLD_SPEED, SET_TORQUE, IDLE, CLEAR_FAULT accepted after ENABLE */
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandCount, 7);
    UtAssert_UINT32_EQ(EventsWithId(DCE_WHEEL_CMD_INF_EID), 6);
}

static void Test_WheelCommands_Rejections(void)
{
    DCE_WheelMask_cmd_t mask;
    DCE_SetTorque_cmd_t trq;
    DCE_SetSpeed_cmd_t  spd;
    unsigned            i;

    UT_SetDefaultReturnValue(UT_KEY(DCE_Proto_SingleWheelMask), 0x0F);
    EnableOk();
    DCE_AppData.Wheels.TorqueSel = 0x07;

    UtAssert_INT32_EQ(SendSetSource(7), -1); /* unknown source */
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_GROUND), 0);

    memset(&mask, 0, sizeof(mask)); /* empty mask */
    SetMsg(&mask, DCE_CMD_MID, DCE_IDLE_CC, sizeof(mask));
    DCE_ProcessCommandPacket();

    memset(&trq, 0, sizeof(trq)); /* wheel 4 cannot be torqued alone */
    trq.WheelMask   = 0x8;
    trq.DurationSec = 1;
    SetMsg(&trq, DCE_CMD_MID, DCE_SET_TORQUE_CC, sizeof(trq));
    DCE_ProcessCommandPacket();

    for (i = 0; i < DCE_WHEELS_MAX; i++) /* every wheel faulted */
    {
        DCE_AppData.Wheels.Fault[i] = DCE_FAULT_LINK;
    }
    DCE_AppData.Wheels.Setpt[0] = DCE_SETPT_IDLE;
    memset(&spd, 0, sizeof(spd));
    spd.WheelMask = 0x1;
    SetMsg(&spd, DCE_CMD_MID, DCE_SET_SPEED_CC, sizeof(spd));
    DCE_ProcessCommandPacket();

    UtAssert_UINT32_EQ(EventsWithId(DCE_WHEEL_CMD_ERR_EID), 4);
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandErrorCount, 4);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Setpt[3], DCE_SETPT_SPEED); /* the torque request changed nothing */
}

static void Test_SpeedRequest(void)
{
    DCE_SpeedReq_cmd_t req;

    memset(&req, 0, sizeof(req));
    req.WheelMask = 0xF;
    req.Rpm[0]    = 400.0f;

    SetMsg(&req, DCE_SPEED_REQ_MID, DCE_SPEED_REQ_CC, sizeof(req) - 1);
    DCE_ProcessCommandPacket();
    UtAssert_UINT32_EQ(DCE_AppData.HkTlm.CtrlRejects, 1);
    UtAssert_UINT32_EQ(DCE_AppData.HkTlm.CtrlRequests, 0);

    SetMsg(&req, DCE_SPEED_REQ_MID, DCE_SPEED_REQ_CC, sizeof(req));
    DCE_ProcessCommandPacket(); /* not enabled */
    UtAssert_UINT32_EQ(DCE_AppData.HkTlm.CtrlRejects, 2);

    EnableOk();
    SetMsg(&req, DCE_SPEED_REQ_MID, DCE_SPEED_REQ_CC, sizeof(req));
    DCE_ProcessCommandPacket(); /* controller does not hold the wheels yet */
    UtAssert_UINT32_EQ(DCE_AppData.HkTlm.CtrlRejects, 3);
    UtAssert_UINT32_EQ(EventsWithId(DCE_CTRL_REJECT_EID), 2);

    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_CONTROLLER), 0);
    SetMsg(&req, DCE_SPEED_REQ_MID, DCE_SPEED_REQ_CC, sizeof(req));
    DCE_ProcessCommandPacket();
    UtAssert_UINT32_EQ(DCE_AppData.HkTlm.CtrlRejects, 3);
    UtAssert_UINT32_EQ(DCE_AppData.HkTlm.CtrlRequests, 3);
    UtAssert_True(DCE_AppData.Wheels.TargetRpm[0] > 399.0f, "controller target applied");
    /* Controller requests do not count as ground commands */
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.CommandCount, 2);
}

static void Test_MgrSafe(void)
{
    MGR_Hk_tlm_t mgr;

    memset(&mgr, 0, sizeof(mgr));
    EnableOk();
    DCE_AppData.HkTlm.SafeInhibit = 2; /* unknown, as after init */

    mgr.SpacecraftMode = MGR_SCIENCE_MODE;
    SetMsg(&mgr, MGR_HK_TLM_MID, 0, sizeof(mgr));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.SafeInhibit, 0);
    UtAssert_UINT32_EQ(EventsWithId(DCE_SAFE_INF_EID), 1);
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_GROUND), 0);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Source, DCE_SOURCE_GROUND);

    SetMsg(&mgr, MGR_HK_TLM_MID, 0, sizeof(mgr));
    DCE_ProcessCommandPacket(); /* same mode: no new event, wheels untouched */
    UtAssert_UINT32_EQ(EventsWithId(DCE_SAFE_INF_EID), 1);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Source, DCE_SOURCE_GROUND);

    mgr.SpacecraftMode = MGR_SAFE_MODE;
    SetMsg(&mgr, MGR_HK_TLM_MID, 0, sizeof(mgr));
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.SafeInhibit, 1);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Source, DCE_SOURCE_NONE);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Setpt[0], DCE_SETPT_IDLE);
    UtAssert_UINT32_EQ(EventsWithId(DCE_SAFE_INF_EID), 2);

    mgr.SpacecraftMode = MGR_SAFE_REBOOT_MODE;
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.SafeInhibit, 1);

    /* A short MGR packet is ignored */
    mgr.SpacecraftMode = MGR_SCIENCE_MODE;
    SetMsg(&mgr, MGR_HK_TLM_MID, 0, sizeof(mgr) - 1);
    DCE_ProcessCommandPacket();
    UtAssert_UINT8_EQ(DCE_AppData.HkTlm.SafeInhibit, 1);
}

/* ---------------------------------------------------------------- link */

static void Test_SendRequest(void)
{
    uint8 buf[4] = {1, 2, 3, 4};

    UtAssert_INT32_EQ(DCE_SendRequest(buf, 4), OS_SUCCESS);
    UtAssert_UINT32_EQ(DCE_AppData.Link.Writes, 1);
    UtAssert_INT32_EQ(DCE_SendRequest(buf, DCE_PROTO_ERR_ARG), OS_ERROR);
    UtAssert_UINT32_EQ(DCE_AppData.Link.EncodeErrors, 1);
    UtAssert_INT32_EQ(DCE_SendRequest(buf, 0), OS_ERROR);
    UtAssert_UINT32_EQ(DCE_AppData.Link.EncodeErrors, 2);
    UT_SetDeferredRetcode(UT_KEY(uart_write_port), 1, 2);
    UtAssert_INT32_EQ(DCE_SendRequest(buf, 4), OS_ERROR);
    UtAssert_UINT32_EQ(DCE_AppData.Link.WriteErrors, 1);
    UtAssert_STUB_COUNT(uart_write_port, 2);
}

static void Test_ReadReply(void)
{
    DCE_Proto_Reply_t reply;
    uint32            start;

    PlanPing();
    UtAssert_INT32_EQ(DCE_ReadReply(60, &reply), DCE_PROTO_REPLY_READY);
    UtAssert_BOOL_TRUE(reply.ping_ok);

    /* A framing error ends the read */
    Feed.Rc = DCE_PROTO_ERR_FRAME;
    UtAssert_INT32_EQ(DCE_ReadReply(60, &reply), DCE_PROTO_ERR_FRAME);

    /* More bytes waiting than the buffer holds: read in buffer-sized pieces */
    PlanPing();
    UT_SetDeferredRetcode(UT_KEY(uart_bytes_available), 1, 1000);
    UT_SetDeferredRetcode(UT_KEY(uart_read_port), 1, (int32)sizeof(DCE_AppData.RxBuf));
    UtAssert_INT32_EQ(DCE_ReadReply(60, &reply), DCE_PROTO_REPLY_READY);
    UtAssert_UINT32_EQ(ReadAsked, sizeof(DCE_AppData.RxBuf));

    /* Nothing arrives: time out after the limit and disarm the decoder */
    PlanSilence();
    UT_SetDefaultReturnValue(UT_KEY(uart_bytes_available), 0);
    start = FakeMs;
    UtAssert_INT32_EQ(DCE_ReadReply(60, &reply), OS_ERROR_TIMEOUT);
    UtAssert_UINT32_EQ(FakeMs - start, 60);
    UtAssert_STUB_COUNT(DCE_Proto_DecoderAbort, 1);

    /* A decoder that takes nothing does not spin forever */
    UT_SetDefaultReturnValue(UT_KEY(uart_bytes_available), 8);
    Feed.Consume = false;
    UtAssert_INT32_EQ(DCE_ReadReply(10, &reply), OS_ERROR_TIMEOUT);
}

static void Test_Ping(void)
{
    PlanPing();
    UtAssert_BOOL_TRUE(DCE_Ping(60));
    UtAssert_STUB_COUNT(uart_flush, 1);

    /* A telemetry reply is not a ping answer */
    PlanTlm(DCE_PROTO_OPMODE_IDLE, 0.0f);
    UtAssert_BOOL_FALSE(DCE_Ping(60));

    PlanPing();
    Feed.Reply.ping_ok = false;
    UtAssert_BOOL_FALSE(DCE_Ping(60));

    /* Encode failure */
    PlanPing();
    UT_SetDeferredRetcode(UT_KEY(DCE_Proto_EncodeRead), 1, DCE_PROTO_ERR_UNAVAILABLE);
    UtAssert_BOOL_FALSE(DCE_Ping(60));
}

/* One link cycle after ENABLE, with the DCE answering telemetry. */
static void Cycle(DCE_Proto_OpMode_t mode, float rpm)
{
    PlanTlm(mode, rpm);
    DCE_LinkCycle();
}

static void Test_LinkCycle_IdleQuiet(void)
{
    EnableOk();
    ModeCount = 0;
    Cycle(DCE_PROTO_OPMODE_IDLE, 0.0f);
    UtAssert_UINT32_EQ(ModeCount, 0);
    UtAssert_STUB_COUNT(DCE_Proto_EncodeWheelSpeed, 0);
    UtAssert_UINT32_EQ(DCE_AppData.Link.RepliesOk, 2); /* ping + this cycle */
    UtAssert_UINT32_EQ(DCE_AppData.Link.LinkCycles, 1);
    UtAssert_UINT8_EQ(DCE_AppData.WheelTlm.ReplyOk, 1);
    UtAssert_STUB_COUNT(CFE_SB_TransmitMsg, 1);
}

static void Test_LinkCycle_GroundSpeed(void)
{
    DCE_SetSpeed_cmd_t spd;

    EnableOk();
    Cycle(DCE_PROTO_OPMODE_IDLE, 0.0f); /* first telemetry */
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_GROUND), 0);

    memset(&spd, 0, sizeof(spd));
    spd.WheelMask = 0xF;
    spd.Rpm[0]    = 1000.0f;
    SetMsg(&spd, DCE_CMD_MID, DCE_SET_SPEED_CC, sizeof(spd));
    DCE_ProcessCommandPacket();

    /* The wheels are idle: the first write switches them all to EXTERNAL */
    ModeCount = 0;
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    UtAssert_UINT32_EQ(ModeCount, 1);
    UtAssert_UINT8_EQ(ModeWheel[0], 0);
    UtAssert_UINT32_EQ(ModeVal[0], DCE_PROTO_WHEEL_EXTERNAL);

    /* Then one all-wheel speed command per cycle, ramping up */
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    UtAssert_UINT8_EQ(SpeedWheel, 0);
    UtAssert_True(SpeedRpm[0] > 0.0f && SpeedRpm[0] < 1000.0f, "ramping (%f rpm)", (double)SpeedRpm[0]);
    UtAssert_True(DCE_AppData.WheelTlm.CmdRpm[0] > 0.0f, "wheel telemetry shows the setpoint");
    UtAssert_True(DCE_AppData.WheelTlm.TargetRpm[0] > 999.0f, "and the target");
    UtAssert_UINT8_EQ(DCE_AppData.WheelTlm.Setpt[0], DCE_SETPT_SPEED);
    UtAssert_UINT8_EQ(DCE_AppData.WheelTlm.OpMode[0], DCE_PROTO_OPMODE_EXTERNAL);
}

static void Test_LinkCycle_TorqueAndFault(void)
{
    DCE_SetTorque_cmd_t trq;
    unsigned            k;

    EnableOk();
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_GROUND), 0);
    memset(&trq, 0, sizeof(trq));
    trq.WheelMask        = 0x1;
    trq.DurationSec      = 2;
    trq.TorqueMilliNm[0] = 1.0f;
    SetMsg(&trq, DCE_CMD_MID, DCE_SET_TORQUE_CC, sizeof(trq));
    DCE_ProcessCommandPacket();

    /* Mixed torque and speed: per-wheel requests, the torque one included */
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    UtAssert_STUB_COUNT(DCE_Proto_EncodeWheelTorque, 1);
    UtAssert_True(SpeedWheel >= 1 && SpeedWheel <= 4, "per-wheel speed");

    /* Overspeed reported by the DCE: fault event, wheel idled */
    PlanTlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    Feed.Reply.tlm.meas_speed_rpm[1] = 5000.0f;
    DCE_LinkCycle();
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Fault[1], DCE_FAULT_OVERSPEED);
    UtAssert_UINT8_EQ(DCE_AppData.WheelTlm.FaultLatched[1], DCE_FAULT_OVERSPEED);
    UtAssert_UINT32_EQ(EventsWithId(DCE_FAULT_ERR_EID), 1);

    /* The torque test ends after its duration (time advances with the link alive) */
    for (k = 0; k < 3; k++)
    {
        FakeMs += 700u;
        Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    }
    UtAssert_UINT32_EQ(EventsWithId(DCE_TORQUE_END_INF_EID), 1);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Fault[0], 0);
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Setpt[0], DCE_SETPT_SPEED);
}

static void Test_LinkCycle_ControllerTimeout(void)
{
    EnableOk();
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_CONTROLLER), 0);
    FakeMs += 501u;
    Cycle(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    UtAssert_UINT32_EQ(EventsWithId(DCE_CTRL_TIMEOUT_EID), 1);
}

static void Test_LinkCycle_ReplyProblems(void)
{
    EnableOk();

    /* Silence: reply timeout, then after LinkTimeoutMs every wheel latches a link fault */
    PlanSilence();
    UT_SetDefaultReturnValue(UT_KEY(uart_bytes_available), 0);
    DCE_LinkCycle();
    UtAssert_UINT32_EQ(DCE_AppData.Link.ReplyTimeouts, 1);
    UtAssert_UINT8_EQ(DCE_AppData.WheelTlm.ReplyOk, 0);
    FakeMs += 1000u;
    DCE_LinkCycle();
    UtAssert_UINT8_EQ(DCE_AppData.Wheels.Fault[0], DCE_FAULT_LINK);
    UtAssert_UINT32_EQ(EventsWithId(DCE_FAULT_ERR_EID), 4);
    UT_SetDefaultReturnValue(UT_KEY(uart_bytes_available), 8);

    /* A check error */
    PlanSilence();
    Feed.Rc = DCE_PROTO_ERR_CRC;
    DCE_LinkCycle();
    UtAssert_UINT32_EQ(EventsWithId(DCE_LINK_ERR_EID), 3);

    /* An unknown telemetry layout is not a good reply */
    PlanTlm(DCE_PROTO_OPMODE_IDLE, 0.0f);
    Feed.Reply.tlm.layout_ok = false;
    DCE_LinkCycle();
    UtAssert_UINT32_EQ(DCE_AppData.Link.LayoutBad, 1);
    UtAssert_UINT8_EQ(DCE_AppData.WheelTlm.ReplyOk, 0);
    UtAssert_UINT32_EQ(EventsWithId(DCE_LAYOUT_ERR_EID), 1);

    /* The read request cannot be encoded */
    UT_SetDeferredRetcode(UT_KEY(DCE_Proto_EncodeRead), 1, DCE_PROTO_ERR_ARG);
    DCE_LinkCycle();
    UtAssert_UINT32_EQ(DCE_AppData.Link.EncodeErrors, 1);

    /* Every cycle publishes wheel telemetry, good reply or not */
    UtAssert_STUB_COUNT(CFE_SB_TransmitMsg, 5);
}

static void Test_LinkCycle_ModeBlocked(void)
{
    unsigned k;

    EnableOk();
    DCE_AppData.Wheels.ModeSel = 0x07; /* wheel 4 cannot be switched alone */
    Cycle(DCE_PROTO_OPMODE_IDLE, 0.0f);
    DCE_AppData.Wheels.Fault[1] = DCE_FAULT_MOTOR;
    UtAssert_INT32_EQ(SendSetSource(DCE_SOURCE_ARG_GROUND), 0);
    ModeCount = 0;
    for (k = 0; k < 4; k++)
    {
        Cycle(DCE_PROTO_OPMODE_IDLE, 0.0f);
    }
    /* Wheels 1 and 3 are switched on their own; wheel 4 is reported, never woken */
    UtAssert_UINT32_EQ(ModeCount, 2);
    UtAssert_UINT8_EQ(ModeWheel[0], 1);
    UtAssert_UINT8_EQ(ModeWheel[1], 3);
    UtAssert_UINT32_EQ(EventsWithId(DCE_MODE_BLOCKED_EID), 1);
}

static void Test_LinkCycle_ResetRequest(void)
{
    EnableOk();
    DCE_AppData.Link.Writes  = 9;
    DCE_AppData.LinkResetReq = true;
    Cycle(DCE_PROTO_OPMODE_IDLE, 0.0f);
    UtAssert_BOOL_FALSE(DCE_AppData.LinkResetReq);
    UtAssert_UINT32_EQ(DCE_AppData.Link.LinkCycles, 1); /* counted after the reset */
    UtAssert_UINT32_EQ(DCE_AppData.LinkSnap.Writes, 1); /* this cycle's read request */
}

/* Stop the link task after a few published cycles. */
static int32 Hook_StopAfter(void *UserObj, int32 StubRetcode, uint32 CallCount, const UT_StubContext_t *Context)
{
    if (CallCount + 1u >= *(uint32 *)UserObj)
    {
        atomic_store(&DCE_AppData.LinkRun, false);
    }
    return StubRetcode;
}

static void Test_LinkTask(void)
{
    static uint32 stop_after = 3;
    uint32        start;

    EnableOk();
    ModeCount = 0;
    PlanTlm(DCE_PROTO_OPMODE_IDLE, 0.0f);
    UT_SetHookFunction(UT_KEY(CFE_SB_TransmitMsg), Hook_StopAfter, &stop_after);
    start = FakeMs;
    DCE_LinkTask();

    UtAssert_UINT32_EQ(DCE_AppData.Link.LinkCycles, 3);
    /* Paced at the poll period */
    UtAssert_UINT32_GTEQ(FakeMs - start, 3u * 50u);
    /* On the way out every wheel is idled */
    UtAssert_UINT32_EQ(ModeCount, 1);
    UtAssert_UINT8_EQ(ModeWheel[0], 0);
    UtAssert_UINT32_EQ(ModeVal[0], DCE_PROTO_WHEEL_IDLE);
    UtAssert_STUB_COUNT(OS_BinSemGive, 1);
    UtAssert_STUB_COUNT(CFE_ES_ExitChildTask, 1);
}

static void Test_LinkTask_SlowCycle(void)
{
    static uint32 stop_after = 1;

    EnableOk();
    /* A cycle longer than the period runs the next one without delay */
    DCE_AppData.PeriodMs = 1;
    PlanTlm(DCE_PROTO_OPMODE_IDLE, 0.0f);
    UT_SetHookFunction(UT_KEY(CFE_SB_TransmitMsg), Hook_StopAfter, &stop_after);
    DCE_LinkTask();
    UtAssert_UINT32_EQ(DCE_AppData.Link.LinkCycles, 1);
}

/*
** The OpenC3 definitions in components/dce/gsw/DCE/cmd_tlm are laid out by
** hand from these structs. Sizes and key offsets pin the two together.
*/
static void Test_MessageLayout(void)
{
    UtAssert_UINT32_EQ(sizeof(CFE_MSG_CommandHeader_t), 8);
    UtAssert_UINT32_EQ(sizeof(CFE_MSG_TelemetryHeader_t), 16);
    UtAssert_UINT32_EQ(sizeof(DCE_NoArgs_cmd_t), 8);
    UtAssert_UINT32_EQ(sizeof(DCE_SetSource_cmd_t), 9);
    UtAssert_UINT32_EQ(sizeof(DCE_SetSpeed_cmd_t), 25);
    UtAssert_UINT32_EQ(sizeof(DCE_HoldSpeed_cmd_t), 29);
    UtAssert_UINT32_EQ(offsetof(DCE_HoldSpeed_cmd_t, RampRpmPerSec), 25);
    UtAssert_UINT32_EQ(sizeof(DCE_SetTorque_cmd_t), 27);
    UtAssert_UINT32_EQ(offsetof(DCE_SetTorque_cmd_t, DurationSec), 9);
    UtAssert_UINT32_EQ(offsetof(DCE_SetTorque_cmd_t, TorqueMilliNm), 11);
    UtAssert_UINT32_EQ(sizeof(DCE_WheelMask_cmd_t), 9);
    UtAssert_UINT32_EQ(sizeof(DCE_SpeedReq_cmd_t), 25);

    UtAssert_UINT32_EQ(sizeof(DCE_Hk_tlm_t), 96);
    UtAssert_UINT32_EQ(offsetof(DCE_Hk_tlm_t, CommandCount), 16);
    UtAssert_UINT32_EQ(offsetof(DCE_Hk_tlm_t, FaultLatched), 24);
    UtAssert_UINT32_EQ(offsetof(DCE_Hk_tlm_t, LinkCycles), 32);
    UtAssert_UINT32_EQ(offsetof(DCE_Hk_tlm_t, FaultLatches), 92);

    UtAssert_UINT32_EQ(sizeof(DCE_Wheel_tlm_t), 166);
    UtAssert_UINT32_EQ(offsetof(DCE_Wheel_tlm_t, Source), 28);
    UtAssert_UINT32_EQ(offsetof(DCE_Wheel_tlm_t, Setpt), 30);
    UtAssert_UINT32_EQ(offsetof(DCE_Wheel_tlm_t, MeasRpm), 50);
    UtAssert_UINT32_EQ(offsetof(DCE_Wheel_tlm_t, CurrentA), 130);
    UtAssert_UINT32_EQ(offsetof(DCE_Wheel_tlm_t, MotorBusV), 162);
}

void UtTest_Setup(void)
{
#define ADD(test) UtTest_Add(test, Setup, Teardown, #test)
    ADD(Test_AppInit_Success);
    ADD(Test_AppInit_ProtocolAbsent);
    ADD(Test_AppInit_Failures);
    ADD(Test_AppMain_RunsAndExits);
    ADD(Test_AppMain_InitFailAndPipeError);
    ADD(Test_AppMain_ExitIdlesWheels);
    ADD(Test_TableValidate);
    ADD(Test_Dispatch);
    ADD(Test_Noop_Reset);
    ADD(Test_Housekeeping);
    ADD(Test_Enable_Success);
    ADD(Test_Enable_KeepsSafeInhibit);
    ADD(Test_Enable_Refusals);
    ADD(Test_Enable_NoAnswer);
    ADD(Test_Enable_TaskFails);
    ADD(Test_Disable);
    ADD(Test_Disable_TaskStuck);
    ADD(Test_WheelCommands_NotEnabled);
    ADD(Test_WheelCommands_Ground);
    ADD(Test_WheelCommands_Rejections);
    ADD(Test_SpeedRequest);
    ADD(Test_MgrSafe);
    ADD(Test_SendRequest);
    ADD(Test_ReadReply);
    ADD(Test_Ping);
    ADD(Test_LinkCycle_IdleQuiet);
    ADD(Test_LinkCycle_GroundSpeed);
    ADD(Test_LinkCycle_TorqueAndFault);
    ADD(Test_LinkCycle_ControllerTimeout);
    ADD(Test_LinkCycle_ReplyProblems);
    ADD(Test_LinkCycle_ModeBlocked);
    ADD(Test_LinkCycle_ResetRequest);
    ADD(Test_LinkTask);
    ADD(Test_LinkTask_SlowCycle);
    ADD(Test_MessageLayout);
#undef ADD
}
