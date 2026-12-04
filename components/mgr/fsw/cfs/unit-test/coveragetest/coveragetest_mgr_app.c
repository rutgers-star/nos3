/*
**  GSC-18128-1, "Core Flight Executive Version 6.7"
**
**  Copyright (c) 2006-2019 United States Government as represented by
**  the Administrator of the National Aeronautics and Space Administration.
**  All Rights Reserved.
**
**  Licensed under the Apache License, Version 2.0 (the "License");
**  you may not use this file except in compliance with the License.
**  You may obtain a copy of the License at
**
**    http://www.apache.org/licenses/LICENSE-2.0
**
**  Unless required by applicable law or agreed to in writing, software
**  distributed under the License is distributed on an "AS IS" BASIS,
**  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
**  See the License for the specific language governing permissions and
**  limitations under the License.
*/

/*
** File: coveragetest_mgr_app.c
**
** Purpose:
** Coverage Unit Test cases for the MGR Application
**
** Notes:
** This implements various test cases to exercise all code
** paths through all functions defined in the MGR application.
**
** It is primarily focused at providing examples of the various
** stub configurations, hook functions, and wrapper calls that
** are often needed when coercing certain code paths through
** complex functions.
*/

/*
 * Includes
 */

#include "mgr_app_coveragetest_common.h"
#include "ut_mgr_app.h"

#include <time.h>

/* to get the MGR_LIB_Function() declaration */

typedef struct
{
    uint16      ExpectedEvent;
    uint32      MatchCount;
    const char *ExpectedFormat;
} UT_CheckEvent_t;

/*
 * An example hook function to check for a specific event.
 */
static int32 UT_CheckEvent_Hook(void *UserObj, int32 StubRetcode, uint32 CallCount, const UT_StubContext_t *Context,
                                va_list va)
{
    UT_CheckEvent_t *State = UserObj;
    uint16           EventId;
    const char      *Spec;

    /*
     * The CFE_EVS_SendEvent stub passes the EventID as the
     * first context argument.
     */
    if (Context->ArgCount > 0)
    {
        EventId = UT_Hook_GetArgValueByName(Context, "EventID", uint16);
        if (EventId == State->ExpectedEvent)
        {
            if (State->ExpectedFormat != NULL)
            {
                Spec = UT_Hook_GetArgValueByName(Context, "Spec", const char *);
                if (Spec != NULL)
                {
                    /*
                     * Example of how to validate the full argument set.
                     * ------------------------------------------------
                     *
                     * If really desired one can call something like:
                     *
                     * char TestText[CFE_MISSION_EVS_MAX_MESSAGE_LENGTH];
                     * vsnprintf(TestText, sizeof(TestText), Spec, va);
                     *
                     * And then compare the output (TestText) to the expected fully-rendered string.
                     *
                     * NOTE: While this can be done, use with discretion - This isn't really
                     * verifying that the FSW code unit generated the correct event text,
                     * rather it is validating what the system snprintf() library function
                     * produces when passed the format string and args.
                     *
                     * This type of check has been demonstrated to make tests very fragile,
                     * because it is influenced by many factors outside the control of the
                     * test case.
                     *
                     * __This derived string is not an actual output of the unit under test__
                     */
                    if (strcmp(Spec, State->ExpectedFormat) == 0)
                    {
                        ++State->MatchCount;
                    }
                }
            }
            else
            {
                ++State->MatchCount;
            }
        }
    }

    return 0;
}

/*
 * Helper function to set up for event checking
 * This attaches the hook function to CFE_EVS_SendEvent
 */
static void UT_CheckEvent_Setup(UT_CheckEvent_t *Evt, uint16 ExpectedEvent, const char *ExpectedFormat)
{
    memset(Evt, 0, sizeof(*Evt));
    Evt->ExpectedEvent  = ExpectedEvent;
    Evt->ExpectedFormat = ExpectedFormat;
    UT_SetVaHookFunction(UT_KEY(CFE_EVS_SendEvent), UT_CheckEvent_Hook, Evt);
}

/*
**********************************************************************************
**          TEST CASE FUNCTIONS
**********************************************************************************
*/

void Test_MGR_AppMain(void)
{
    CFE_SB_MsgId_t MsgId = CFE_SB_INVALID_MSG_ID;

    /*
     * Test Case For:
     * void MGR_AppMain( void )
     */

    UT_CheckEvent_t EventTest;

    /*
     * MGR_AppMain does not return a value,
     * but it has several internal decision points
     * that need to be exercised here.
     *
     * First call it in "nominal" mode where all
     * dependent calls should be successful by default.
     */
    MGR_AppMain();

    /*
     * Confirm that CFE_ES_ExitApp() was called at the end of execution
     */
    UtAssert_True(UT_GetStubCount(UT_KEY(CFE_ES_ExitApp)) == 1, "CFE_ES_ExitApp() called");

    /*
     * Now set up individual cases for each of the error paths.
     * The first is for MGR_AppInit().  As this is in the same
     * code unit, it is not a stub where the return code can be
     * easily set.  In order to get this to fail, an underlying
     * call needs to fail, and the error gets propagated through.
     * The call to CFE_EVS_Register is the first opportunity.
     * Any identifiable (non-success) return code should work.
     */
    UT_SetDeferredRetcode(UT_KEY(CFE_EVS_Register), 1, CFE_EVS_INVALID_PARAMETER);

    /*
     * Just call the function again.  It does not return
     * the value, so there is nothing to test for here directly.
     * However, it should show up in the coverage report that
     * the MGR_AppInit() failure path was taken.
     */
    MGR_AppMain();

    /*
     * This can validate that the internal "RunStatus" was
     * set to CFE_ES_RunStatus_APP_ERROR, by querying the struct directly.
     *
     * It is always advisable to include the _actual_ values
     * when asserting on conditions, so if/when it fails, the
     * log will show what the incorrect value was.
     */
    UtAssert_True(MGR_AppData.RunStatus == CFE_ES_RunStatus_APP_ERROR,
                  "MGR_AppData.RunStatus (%lu) == CFE_ES_RunStatus_APP_ERROR", (unsigned long)MGR_AppData.RunStatus);

    /*
     * Note that CFE_ES_RunLoop returns a boolean value,
     * so in order to exercise the internal "while" loop,
     * it needs to return TRUE.  But this also needs to return
     * FALSE in order to get out of the loop, otherwise
     * it will stay there infinitely.
     *
     * The deferred retcode will accomplish this.
     */
    UT_SetDeferredRetcode(UT_KEY(CFE_ES_RunLoop), 1, true);

    /* Set up buffer for command processing */
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &MsgId, sizeof(MsgId), false);

    /*
     * Invoke again
     */
    MGR_AppMain();

    /*
     * Confirm that CFE_SB_ReceiveBuffer() (inside the loop) was called
     */
    UtAssert_True(UT_GetStubCount(UT_KEY(CFE_SB_ReceiveBuffer)) == 1, "CFE_SB_ReceiveBuffer() called");

    /*
     * Now also make the CFE_SB_ReceiveBuffer call fail,
     * to exercise that error path.  This sends an
     * event which can be checked with a hook function.
     */
    UT_SetDeferredRetcode(UT_KEY(CFE_ES_RunLoop), 1, true);
    UT_SetDeferredRetcode(UT_KEY(CFE_SB_ReceiveBuffer), 1, CFE_SB_PIPE_RD_ERR);
    UT_CheckEvent_Setup(&EventTest, MGR_PIPE_ERR_EID, "MGR: SB Pipe Read Error = %d");

    /*
     * Invoke again
     */
    MGR_AppMain();

    /*
     * Confirm that the event was generated
     */
    UtAssert_True(EventTest.MatchCount == 1, "MGR_PIPE_ERR_EID generated (%u)", (unsigned int)EventTest.MatchCount);
}

void Test_MGR_AppInit(void)
{
    /*
     * Test Case For:
     * int32 MGR_AppInit( void )
     */

    /* nominal case should return CFE_SUCCESS */
    UT_TEST_FUNCTION_RC(MGR_AppInit(), CFE_SUCCESS);

    /* trigger a failure for each of the sub-calls,
     * and confirm a write to syslog for each.
     * Note that this count accumulates, because the status
     * is _not_ reset between these test cases. */
    UT_SetDeferredRetcode(UT_KEY(CFE_EVS_Register), 1, CFE_EVS_INVALID_PARAMETER);
    UT_TEST_FUNCTION_RC(MGR_AppInit(), CFE_EVS_INVALID_PARAMETER);
    UtAssert_True(UT_GetStubCount(UT_KEY(CFE_ES_WriteToSysLog)) == 1, "CFE_ES_WriteToSysLog() called");

    UT_SetDeferredRetcode(UT_KEY(CFE_SB_CreatePipe), 1, CFE_SB_BAD_ARGUMENT);
    UT_TEST_FUNCTION_RC(MGR_AppInit(), CFE_SB_BAD_ARGUMENT);

    UT_SetDeferredRetcode(UT_KEY(CFE_SB_Subscribe), 1, CFE_SB_BAD_ARGUMENT);
    UT_TEST_FUNCTION_RC(MGR_AppInit(), CFE_SB_BAD_ARGUMENT);

    UT_SetDeferredRetcode(UT_KEY(CFE_SB_Subscribe), 2, CFE_SB_BAD_ARGUMENT);
    UT_TEST_FUNCTION_RC(MGR_AppInit(), CFE_SB_BAD_ARGUMENT);

    UT_SetDeferredRetcode(UT_KEY(CFE_SB_SubscribeLocal), 1, CFE_SB_BAD_ARGUMENT);
    UT_TEST_FUNCTION_RC(MGR_AppInit(), CFE_SB_BAD_ARGUMENT);

    UT_SetDeferredRetcode(UT_KEY(CFE_EVS_SendEvent), 1, CFE_SB_BAD_ARGUMENT);
    UT_TEST_FUNCTION_RC(MGR_AppInit(), CFE_SB_BAD_ARGUMENT);
}

void Test_MGR_ProcessTelemetryRequest(void)
{
    CFE_SB_MsgId_t    TestMsgId;
    UT_CheckEvent_t   EventTest;
    CFE_MSG_FcnCode_t FcnCode;
    FcnCode = MGR_REQ_HK_TLM;

    TestMsgId = CFE_SB_ValueToMsgId(MGR_CMD_MID);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);

    UT_CheckEvent_Setup(&EventTest, MGR_REQ_DATA_ERR_EID, NULL);
    MGR_ProcessTelemetryRequest();
    UtAssert_True(EventTest.MatchCount == 0, "MGR_REQ_DATA_ERR_EID generated (%u)", (unsigned int)EventTest.MatchCount);

    FcnCode = 99;
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    MGR_ProcessTelemetryRequest();
    UtAssert_True(EventTest.MatchCount == 0, "MGR_REQ_DATA_ERR_EID generated (%u)", (unsigned int)EventTest.MatchCount);
}

void Test_MGR_ProcessCommandPacket(void)
{
    /*
     * Test Case For:
     * void MGR_ProcessCommandPacket
     */
    /* a buffer large enough for any command message */
    union
    {
        CFE_SB_Buffer_t  SBBuf;
        MGR_NoArgs_cmd_t Noop;
    } TestMsg;
    CFE_SB_MsgId_t    TestMsgId;
    CFE_MSG_FcnCode_t FcnCode;
    size_t            MsgSize;
    UT_CheckEvent_t   EventTest;

    memset(&TestMsg, 0, sizeof(TestMsg));
    UT_CheckEvent_Setup(&EventTest, MGR_PROCESS_CMD_ERR_EID, NULL);

    /*
     * The CFE_MSG_GetMsgId() stub uses a data buffer to hold the
     * message ID values to return.
     */
    TestMsgId = CFE_SB_ValueToMsgId(MGR_CMD_MID);
    FcnCode   = MGR_NOOP_CC;
    MsgSize   = sizeof(TestMsg.Noop);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &MsgSize, sizeof(MsgSize), false);
    MGR_ProcessCommandPacket();
    UtAssert_True(EventTest.MatchCount == 0, "MGR_CMD_ERR_EID not generated (%u)", (unsigned int)EventTest.MatchCount);

    TestMsgId = CFE_SB_ValueToMsgId(MGR_REQ_HK_MID);
    FcnCode   = MGR_REQ_HK_TLM;
    MsgSize   = sizeof(TestMsg.Noop);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &MsgSize, sizeof(MsgSize), false);
    MGR_ProcessCommandPacket();
    UtAssert_True(EventTest.MatchCount == 0, "MGR_CMD_ERR_EID not generated (%u)", (unsigned int)EventTest.MatchCount);

    /* invalid message id */
    TestMsgId = CFE_SB_INVALID_MSG_ID;
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    MGR_ProcessCommandPacket();
    UtAssert_True(EventTest.MatchCount == 1, "MGR_CMD_ERR_EID generated (%u)", (unsigned int)EventTest.MatchCount);
}

void Test_MGR_ProcessGroundCommand(void)
{
    /*
     * Test Case For:
     * void MGR_ProcessGroundCommand
     */
    CFE_SB_MsgId_t    TestMsgId = CFE_SB_ValueToMsgId(MGR_CMD_MID);
    CFE_MSG_FcnCode_t FcnCode;
    size_t            Size;

    /* a buffer large enough for any command message */
    union
    {
        CFE_SB_Buffer_t  SBBuf;
        MGR_NoArgs_cmd_t Noop;
        MGR_NoArgs_cmd_t Reset;
    } TestMsg;
    UT_CheckEvent_t EventTest;

    memset(&TestMsg, 0, sizeof(TestMsg));

    /*
     * call with each of the supported command codes
     * The CFE_MSG_GetFcnCode stub allows the code to be
     * set to whatever is needed.  There is no return
     * value here and the actual implementation of these
     * commands have separate test cases, so this just
     * needs to exercise the "switch" statement.
     */

    /* test dispatch of NOOP */
    FcnCode = MGR_NOOP_CC;
    Size    = sizeof(TestMsg.Noop);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &Size, sizeof(Size), false);
    UT_CheckEvent_Setup(&EventTest, MGR_CMD_NOOP_INF_EID, NULL);
    MGR_ProcessGroundCommand();
    UtAssert_True(EventTest.MatchCount == 1, "MGR_CMD_NOOP_INF_EID generated (%u)", (unsigned int)EventTest.MatchCount);
    /* test failure of command length */
    FcnCode = MGR_NOOP_CC;
    Size    = (size_t)99;
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &Size, sizeof(Size), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_CheckEvent_Setup(&EventTest, MGR_LEN_ERR_EID, NULL);
    MGR_ProcessGroundCommand();
    UtAssert_True(EventTest.MatchCount == 1, "MGR_LEN_ERR_EID generated (%u)", (unsigned int)EventTest.MatchCount);
    /* test dispatch of RESET */
    FcnCode = MGR_RESET_COUNTERS_CC;
    Size    = sizeof(TestMsg.Reset);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &Size, sizeof(Size), false);
    UT_CheckEvent_Setup(&EventTest, MGR_CMD_RESET_INF_EID, NULL);
    MGR_ProcessGroundCommand();
    UtAssert_True(EventTest.MatchCount == 1, "MGR_CMD_RESET_INF_EID generated (%u)",
                  (unsigned int)EventTest.MatchCount);
    /* test failure of command length */
    FcnCode = MGR_RESET_COUNTERS_CC;
    Size    = (size_t)99;
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &Size, sizeof(Size), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_CheckEvent_Setup(&EventTest, MGR_LEN_ERR_EID, NULL);
    MGR_ProcessGroundCommand();
    UtAssert_True(EventTest.MatchCount == 1, "MGR_LEN_ERR_EID generated (%u)", (unsigned int)EventTest.MatchCount);
    /* test an invalid CC */
    FcnCode = 99;
    Size    = sizeof(TestMsg.Noop);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &TestMsgId, sizeof(TestMsgId), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &FcnCode, sizeof(FcnCode), false);
    UT_CheckEvent_Setup(&EventTest, MGR_CMD_ERR_EID, NULL);
    MGR_ProcessGroundCommand();
    UtAssert_True(EventTest.MatchCount == 1, "MGR_CMD_ERR_EID generated (%u)", (unsigned int)EventTest.MatchCount);
}

static void SendModeTestCommand(uint32 Mid, CFE_MSG_FcnCode_t Code, size_t Size, uint8 Value, uint16 ExpectedEvent)
{
    MGR_U8_cmd_t      Command = {.U8 = Value};
    CFE_SB_MsgId_t    MsgId = CFE_SB_ValueToMsgId(Mid);
    UT_CheckEvent_t   Event;

    UT_ResetState(UT_KEY(CFE_MSG_GetMsgId));
    UT_ResetState(UT_KEY(CFE_MSG_GetFcnCode));
    UT_ResetState(UT_KEY(CFE_MSG_GetSize));
    UT_ResetState(UT_KEY(CFE_EVS_SendEvent));
    /* Packet dispatch, command handling, and length rejection may each read the MID. */
    for (size_t i = 0; i < 3; i++)
    {
        UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &MsgId, sizeof(MsgId), true);
    }
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &Code, sizeof(Code), true);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &Code, sizeof(Code), true);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &Size, sizeof(Size), true);
    UT_CheckEvent_Setup(&Event, ExpectedEvent, NULL);
    MGR_AppData.MsgPtr = CFE_MSG_PTR(Command.CmdHeader);
    MGR_ProcessCommandPacket();
    MGR_AppData.MsgPtr = NULL;
    UtAssert_UINT32_EQ(Event.MatchCount, 1);
    UT_ResetState(UT_KEY(CFE_EVS_SendEvent));
}

static void SetMode(uint8 mode, uint16 expected_event)
{
    SendModeTestCommand(MGR_CMD_MID, MGR_SET_MODE_CC, sizeof(MGR_U8_cmd_t), mode, expected_event);
}

#if MGR_CFG_NOS3_MODE_OUTPUTS
static void SimulateTransition(uint8 transition, uint16 expected_event)
{
    SendModeTestCommand(MGR_CMD_MID, MGR_NOS3_TEST_TRANSITION_CC, sizeof(MGR_U8_cmd_t), transition, expected_event);
}

static void StartExperiment(void)
{
    SimulateTransition(MGR_TEST_CHECKOUT_READY, MGR_TEST_TRANSITION_INF_EID);
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_INF_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SCIENCE_MODE);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn & (MGR_CFG_PAY_LINK | MGR_CFG_EXPERIMENT_ACCESS),
                       MGR_CFG_PAY_LINK);
}
#endif

void Test_MGR_SafeModeLatch(void)
{
    const uint8 SafeModes[] = {MGR_SAFE_MODE, MGR_SAFE_REBOOT_MODE};
    const uint8 SetModeTargets[] = {MGR_SAFE_MODE, MGR_SAFE_REBOOT_MODE, MGR_SCIENCE_MODE,
                                   MGR_SCIENCE_REBOOT_MODE, MGR_IDLE_MODE, 0, UINT8_MAX};

    for (size_t i = 0; i < sizeof(SafeModes); i++)
    {
        MGR_AppData.HkTelemetryPkt.SpacecraftMode = MGR_IDLE_MODE;
        if (SafeModes[i] == MGR_SAFE_MODE)
        {
            SetMode(MGR_SAFE_MODE, MGR_CMD_SETMODE_INF_EID);
        }
        else
        {
            SendModeTestCommand(MGR_CMD_MID, MGR_REBOOT_PREP_CC, sizeof(MGR_NoArgs_cmd_t), 0,
                                MGR_CMD_REBOOT_PREP_INF_EID);
        }
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        MGR_ResetCounters();

        /* Replay the SCIENCE command formerly sent by LC AP25/SC RTS025. */
        for (size_t j = 0; j < sizeof(SetModeTargets); j++)
        {
            SendModeTestCommand(MGR_CMD_MID, MGR_SET_MODE_CC, sizeof(MGR_U8_cmd_t), SetModeTargets[j],
                                MGR_CMD_SETMODE_ERR_EID);
            UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        }
        SendModeTestCommand(MGR_CMD_MID, MGR_SET_MODE_CC, sizeof(MGR_NoArgs_cmd_t), MGR_SCIENCE_MODE, MGR_LEN_ERR_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        SendModeTestCommand(MGR_CMD_MID, MGR_EXIT_SAFE_CC, sizeof(MGR_NoArgs_cmd_t) + 1, 0, MGR_LEN_ERR_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        SendModeTestCommand(MGR_REQ_HK_MID, MGR_EXIT_SAFE_CC, sizeof(MGR_NoArgs_cmd_t), 0, MGR_DEVICE_TLM_ERR_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        SendModeTestCommand(MGR_CMD_MID, 127, sizeof(MGR_NoArgs_cmd_t), 0, MGR_CMD_ERR_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.CommandCount, 0);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.CommandErrorCount, sizeof(SetModeTargets) + 4);

        /* The other MGR commands used by the onboard RTS tables change only science telemetry. */
        SendModeTestCommand(MGR_CMD_MID, MGR_UPDATE_SCI_STATUS_CC, sizeof(MGR_U8_cmd_t), SS_SCIENCE_INITIALIZED,
                            MGR_CMD_UPDATE_SCI_STATUS_INF_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        SendModeTestCommand(MGR_CMD_MID, MGR_SCI_PASS_INC_CC, sizeof(MGR_NoArgs_cmd_t), 0, MGR_CMD_RESET_SCIPASS_INF_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        SendModeTestCommand(MGR_CMD_MID, MGR_REBOOT_PREP_CC, sizeof(MGR_NoArgs_cmd_t), 0,
                            MGR_CMD_REBOOT_PREP_INF_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
#if MGR_CFG_NOS3_MODE_OUTPUTS
        SimulateTransition(MGR_TEST_CHECKOUT_READY, MGR_TEST_TRANSITION_ERR_EID);
        SimulateTransition(MGR_TEST_EXPERIMENT_COMPLETE, MGR_TEST_TRANSITION_ERR_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        SimulateTransition(MGR_TEST_DETUMBLE_BEGIN, MGR_TEST_TRANSITION_INF_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
        UtAssert_UINT8_EQ(MGR_AppData.ModeConfig.Attitude, MGR_ATTITUDE_COARSE_SUN);
        SimulateTransition(MGR_TEST_DETUMBLE_COMPLETE, MGR_TEST_TRANSITION_INF_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);
#endif
        SendModeTestCommand(MGR_CMD_MID, MGR_ABORT_EXPERIMENT_CC, sizeof(MGR_NoArgs_cmd_t), 0,
                            MGR_TEST_TRANSITION_ERR_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, SafeModes[i]);

        SendModeTestCommand(MGR_CMD_MID, MGR_EXIT_SAFE_CC, sizeof(MGR_NoArgs_cmd_t), 0, MGR_CMD_EXITSAFE_INF_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
        SendModeTestCommand(MGR_CMD_MID, MGR_EXIT_SAFE_CC, sizeof(MGR_NoArgs_cmd_t), 0, MGR_CMD_EXITSAFE_ERR_EID);
        UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
    }

    /* Replaying the old autonomous SCIENCE_REBOOT -> SCIENCE command cannot skip checkout. */
    MGR_AppData.HkTelemetryPkt.SpacecraftMode = MGR_SCIENCE_REBOOT_MODE;
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SCIENCE_REBOOT_MODE);
}

void Test_MGR_ModeConfig(void)
{
    const uint32 always_on = MGR_CFG_BUS_OBC | MGR_CFG_SOH_STORAGE | MGR_CFG_IMU | MGR_CFG_MAGNETOMETER |
                             MGR_CFG_HEATER_CONTROL | MGR_CFG_GROUND_COMMAND | MGR_CFG_SOH_DOWNLINK | MGR_CFG_EPS;
    const struct
    {
        uint8 Mode;
        uint8 Attitude;
        uint32 DesiredOn;
    } cases[] = {
        {MGR_SAFE_MODE, MGR_ATTITUDE_COARSE_SUN, MGR_CFG_MAGNETORQUERS},
        {MGR_SAFE_REBOOT_MODE, MGR_ATTITUDE_COARSE_SUN, MGR_CFG_MAGNETORQUERS},
        {MGR_SCIENCE_REBOOT_MODE, MGR_ATTITUDE_COARSE_SUN, MGR_CFG_MAGNETORQUERS},
        {MGR_IDLE_MODE, MGR_ATTITUDE_FINE_SUN,
         MGR_CFG_EXPERIMENT_STORE | MGR_CFG_REACTION_WHEELS | MGR_CFG_MAGNETORQUERS | MGR_CFG_STAR_TRACKER |
             MGR_CFG_EXPERIMENT_ACCESS},
        {MGR_SCIENCE_MODE, MGR_ATTITUDE_SLEW,
         MGR_CFG_PAY_OBC | MGR_CFG_PAY_LINK | MGR_CFG_EXPERIMENT_STORE | MGR_CFG_REACTION_WHEELS | MGR_CFG_DCE |
             MGR_CFG_MSS_LSS},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        uint32 mapped = 0;

        MGR_ApplyModeOutputs(cases[i].Mode);
        UtAssert_UINT8_EQ(MGR_AppData.ModeConfig.SpacecraftMode, cases[i].Mode);
        UtAssert_UINT8_EQ(MGR_AppData.ModeConfig.Attitude, cases[i].Attitude);
        UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn, always_on | cases[i].DesiredOn);
#if MGR_CFG_NOS3_MODE_OUTPUTS
        mapped = MGR_CFG_REACTION_WHEELS | MGR_CFG_MAGNETORQUERS | MGR_CFG_STAR_TRACKER | MGR_CFG_IMU |
                 MGR_CFG_MAGNETOMETER | MGR_CFG_HEATER_CONTROL;
        if (cases[i].Attitude == MGR_ATTITUDE_COARSE_SUN)
        {
            mapped |= MGR_CFG_ATTITUDE_COMMAND;
        }
#endif
        UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.Mapped, mapped);
        UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.Sent, mapped);
        UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.Failed, 0);
    }
}

void Test_MGR_ExperimentInterlock(void)
{
    uint8 error_count = 1;

    MGR_ResetCounters();
    MGR_AppData.HkTelemetryPkt.SpacecraftMode = MGR_IDLE_MODE;
    MGR_ApplyModeOutputs(MGR_IDLE_MODE);
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
#if MGR_CFG_NOS3_MODE_OUTPUTS
    SimulateTransition(MGR_TEST_CHECKOUT_READY, MGR_TEST_TRANSITION_INF_EID);
    MGR_AppData.CheckoutExpiresMs = 1;
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);

    /* Failure dispatching one wheel command denies Experiment and reapplies Idle. */
    SimulateTransition(MGR_TEST_CHECKOUT_READY, MGR_TEST_TRANSITION_INF_EID);
    UT_SetDeferredRetcode(UT_KEY(CFE_SB_TransmitMsg), 1, CFE_SB_BAD_ARGUMENT);
    SetMode(MGR_SCIENCE_MODE, MGR_MODE_DISPATCH_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
    UtAssert_True(MGR_AppData.ExperimentDeadlineMs == 0, "failed entry clears the experiment deadline");
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    error_count += 3;
#else
    SendModeTestCommand(MGR_CMD_MID, MGR_NOS3_TEST_TRANSITION_CC, sizeof(MGR_U8_cmd_t), MGR_TEST_CHECKOUT_READY,
                        MGR_TEST_TRANSITION_ERR_EID);
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    error_count += 2;
#endif
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
    UtAssert_UINT8_EQ(MGR_AppData.ModeConfig.SpacecraftMode, MGR_IDLE_MODE);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn & MGR_CFG_PAY_LINK, 0);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.CommandErrorCount, error_count);
}

#if MGR_CFG_NOS3_MODE_OUTPUTS
void Test_MGR_ExperimentTransitions(void)
{
    UT_CheckEvent_t Event;
    struct timespec before_start;
    struct timespec after_start;
    uint64 deadline;

    MGR_AppData.HkTelemetryPkt.SpacecraftMode = MGR_IDLE_MODE;
    MGR_ApplyModeOutputs(MGR_IDLE_MODE);
    SimulateTransition(MGR_TEST_EXPERIMENT_COMPLETE, MGR_TEST_TRANSITION_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);

    StartExperiment();
    SetMode(MGR_IDLE_MODE, MGR_CMD_SETMODE_ERR_EID);
    SetMode(MGR_SCIENCE_REBOOT_MODE, MGR_CMD_SETMODE_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SCIENCE_MODE);
    SimulateTransition(MGR_TEST_EXPERIMENT_COMPLETE, MGR_EXPERIMENT_EXIT_INF_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn & (MGR_CFG_PAY_LINK | MGR_CFG_EXPERIMENT_ACCESS),
                       MGR_CFG_EXPERIMENT_ACCESS);
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);

    StartExperiment();
    SendModeTestCommand(MGR_CMD_MID, MGR_ABORT_EXPERIMENT_CC, sizeof(MGR_NoArgs_cmd_t), 0, MGR_EXPERIMENT_EXIT_INF_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
    UtAssert_True(MGR_AppData.ExperimentDeadlineMs == 0, "operator abort clears the experiment deadline");

    UtAssert_INT32_EQ(clock_gettime(CLOCK_MONOTONIC, &before_start), 0);
    StartExperiment();
    UtAssert_INT32_EQ(clock_gettime(CLOCK_MONOTONIC, &after_start), 0);
    deadline = MGR_AppData.ExperimentDeadlineMs;
    UtAssert_True(deadline >= (uint64)before_start.tv_sec * 1000 + before_start.tv_nsec / 1000000 + 500000 &&
                      deadline <= (uint64)after_start.tv_sec * 1000 + after_start.tv_nsec / 1000000 + 500000,
                  "experiment terminates 500 seconds after start");
    UT_CheckEvent_Setup(&Event, MGR_EXPERIMENT_EXIT_INF_EID, NULL);
    MGR_CheckExperimentDeadline(deadline - 1);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SCIENCE_MODE);
    UtAssert_UINT32_EQ(Event.MatchCount, 0);
    MGR_CheckExperimentDeadline(deadline);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
    UtAssert_UINT32_EQ(Event.MatchCount, 1);

    StartExperiment();
    SetMode(MGR_SAFE_MODE, MGR_CMD_SETMODE_INF_EID);
    MGR_CheckExperimentDeadline(UINT64_MAX);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_MODE);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn & (MGR_CFG_PAY_LINK | MGR_CFG_EXPERIMENT_ACCESS), 0);
    UtAssert_True(MGR_AppData.ExperimentDeadlineMs == 0, "Safe clears the experiment deadline");
}

void Test_MGR_DetumbleTransitions(void)
{
    const uint32 inhibited = MGR_CFG_PAY_OBC | MGR_CFG_PAY_LINK | MGR_CFG_STAR_TRACKER | MGR_CFG_EXPERIMENT_ACCESS;
    const uint32 essential = MGR_CFG_GROUND_COMMAND | MGR_CFG_SOH_DOWNLINK | MGR_CFG_MAGNETORQUERS;

    MGR_AppData.HkTelemetryPkt.SpacecraftMode = MGR_IDLE_MODE;
    MGR_ApplyModeOutputs(MGR_IDLE_MODE);
    StartExperiment();
    SimulateTransition(MGR_TEST_DETUMBLE_BEGIN, MGR_TEST_TRANSITION_INF_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
    UtAssert_UINT8_EQ(MGR_AppData.ModeConfig.Attitude, MGR_ATTITUDE_RATE_DAMPING);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn & inhibited, 0);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn & essential, essential);
    UtAssert_True(MGR_AppData.ExperimentDeadlineMs == 0, "detumble clears the experiment deadline");
    SetMode(MGR_IDLE_MODE, MGR_CMD_SETMODE_INF_EID);
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    SimulateTransition(MGR_TEST_CHECKOUT_READY, MGR_TEST_TRANSITION_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.ModeConfig.Attitude, MGR_ATTITUDE_RATE_DAMPING);

    UT_SetDeferredRetcode(UT_KEY(CFE_SB_TransmitMsg), 1, CFE_SB_BAD_ARGUMENT);
    SimulateTransition(MGR_TEST_DETUMBLE_COMPLETE, MGR_TEST_TRANSITION_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.ModeConfig.Attitude, MGR_ATTITUDE_RATE_DAMPING);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn & inhibited, 0);
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);

    SimulateTransition(MGR_TEST_DETUMBLE_COMPLETE, MGR_TEST_TRANSITION_INF_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_IDLE_MODE);
    UtAssert_UINT8_EQ(MGR_AppData.ModeConfig.Attitude, MGR_ATTITUDE_FINE_SUN);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.DesiredOn & inhibited, MGR_CFG_STAR_TRACKER | MGR_CFG_EXPERIMENT_ACCESS);
    UtAssert_UINT32_EQ(MGR_AppData.ModeConfig.Sent & (MGR_CFG_ATTITUDE_COMMAND | MGR_CFG_SIM_STOP_BDOT),
                       MGR_CFG_SIM_STOP_BDOT);
    SetMode(MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
}
#endif

static int32 ClearPacketOnInit(void *UserObj, int32 StubRetcode, uint32 CallCount, const UT_StubContext_t *Context)
{
    CFE_MSG_Message_t *MsgPtr = UT_Hook_GetArgValueByName(Context, "MsgPtr", CFE_MSG_Message_t *);
    CFE_MSG_Size_t Size = UT_Hook_GetArgValueByName(Context, "Size", CFE_MSG_Size_t);

    /* The real CFE_MSG_Init clears the entire packet, including its payload. */
    memset(MsgPtr, 0, Size);
    return StubRetcode;
}

void Test_MGR_RestoreSafeModeLatch(void)
{
    MGR_Hk_tlm_t Saved = {.SpacecraftMode = MGR_SAFE_MODE, .BootCounter = 7, .SciPassCount = 42};
    uint8 Prepared[sizeof(Saved) + 1] = {0};
    uint8 Oversized[sizeof(Saved) + 1] = {0};

    UT_SetHookFunction(UT_KEY(CFE_MSG_Init), ClearPacketOnInit, NULL);

    UT_SetDataBuffer(UT_KEY(OS_TimedRead), &Saved, sizeof(Saved), false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_MODE);
    UtAssert_UINT16_EQ(MGR_AppData.HkTelemetryPkt.BootCounter, 7);
    UtAssert_UINT16_EQ(MGR_AppData.HkTelemetryPkt.SciPassCount, 42);
    SendModeTestCommand(MGR_CMD_MID, MGR_SET_MODE_CC, sizeof(MGR_U8_cmd_t), MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_MODE);

    uint16 anomaly_count = MGR_AppData.HkTelemetryPkt.AnomRebootCtr;
    UT_SetDataBuffer(UT_KEY(OS_write), Prepared, sizeof(Prepared), false);
    SendModeTestCommand(MGR_CMD_MID, MGR_REBOOT_PREP_CC, sizeof(MGR_NoArgs_cmd_t), 0, MGR_CMD_REBOOT_PREP_INF_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_MODE);
    UtAssert_UINT32_EQ(UT_GetStubCount(UT_KEY(OS_rename)), 1);
    UT_SetDataBuffer(UT_KEY(OS_TimedRead), Prepared, sizeof(Prepared), false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_MODE);
    UtAssert_UINT16_EQ(MGR_AppData.HkTelemetryPkt.BootCounter, 8);
    UtAssert_UINT16_EQ(MGR_AppData.HkTelemetryPkt.AnomRebootCtr, anomaly_count);

    Saved.SpacecraftMode = MGR_SAFE_REBOOT_MODE;
    UT_SetDataBuffer(UT_KEY(OS_TimedRead), &Saved, sizeof(Saved), false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);
    UtAssert_UINT16_EQ(MGR_AppData.HkTelemetryPkt.BootCounter, 8);
    SendModeTestCommand(MGR_CMD_MID, MGR_SET_MODE_CC, sizeof(MGR_U8_cmd_t), MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);

    UT_SetDeferredRetcode(UT_KEY(OS_OpenCreate), 1, OS_ERROR);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);

    Saved.SpacecraftMode = MGR_SCIENCE_MODE;
    UT_SetDataBuffer(UT_KEY(OS_TimedRead), &Saved, sizeof(Saved), false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);

    Saved.SpacecraftMode = MGR_IDLE_MODE;
    UT_SetDataBuffer(UT_KEY(OS_TimedRead), &Saved, sizeof(Saved), false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);

    Saved.SpacecraftMode = MGR_SCIENCE_REBOOT_MODE;
    UT_SetDataBuffer(UT_KEY(OS_TimedRead), &Saved, sizeof(Saved) - 1, false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);
    UtAssert_UINT16_EQ(MGR_AppData.HkTelemetryPkt.SciPassCount, 0);

    Saved.SpacecraftMode = UINT8_MAX;
    UT_SetDataBuffer(UT_KEY(OS_TimedRead), &Saved, sizeof(Saved), false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);
    UtAssert_UINT16_EQ(MGR_AppData.HkTelemetryPkt.SciPassCount, 0);

    Saved.SpacecraftMode = MGR_SAFE_MODE;
    memcpy(Oversized, &Saved, sizeof(Saved));
    UT_SetDataBuffer(UT_KEY(OS_TimedRead), Oversized, sizeof(Oversized), false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);
    UtAssert_UINT16_EQ(MGR_AppData.HkTelemetryPkt.SciPassCount, 0);
}

void Test_MGR_SelectBootMode(void)
{
    const uint8 modes[] = {0, MGR_SAFE_MODE, MGR_SAFE_REBOOT_MODE, MGR_SCIENCE_MODE,
                           MGR_SCIENCE_REBOOT_MODE, MGR_IDLE_MODE, UINT8_MAX};

    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i)
    {
        const uint8 expected = modes[i] == MGR_SAFE_MODE ? MGR_SAFE_MODE : MGR_SAFE_REBOOT_MODE;
        UtAssert_UINT8_EQ(MGR_SelectBootMode(modes[i], false), expected);
        UtAssert_UINT8_EQ(MGR_SelectBootMode(modes[i], true), MGR_SAFE_MODE);
    }
}

void Test_MGR_SaveSafeModeFailure(void)
{
    MGR_Hk_tlm_t StaleSnapshot = {.SpacecraftMode = MGR_SCIENCE_REBOOT_MODE};

    UT_SetHookFunction(UT_KEY(CFE_MSG_Init), ClearPacketOnInit, NULL);
    /* A failed save entering SAFE leaves the preceding SCIENCE_REBOOT snapshot. */
    MGR_AppData.HkTelemetryPkt.SpacecraftMode = MGR_SCIENCE_REBOOT_MODE;
    UT_SetDeferredRetcode(UT_KEY(OS_write), 1, sizeof(MGR_Hk_tlm_t) - 1);
    SendModeTestCommand(MGR_CMD_MID, MGR_SET_MODE_CC, sizeof(MGR_U8_cmd_t), MGR_SAFE_MODE, MGR_HK_SAVE_ERR_EID);
    UtAssert_UINT32_EQ(UT_GetStubCount(UT_KEY(OS_rename)), 0);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_MODE);

    UT_SetDataBuffer(UT_KEY(OS_TimedRead), &StaleSnapshot, sizeof(StaleSnapshot), false);
    MGR_RestoreHkFile();
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);

    /* After restart, replaying the old RTS025 command still cannot release the latch. */
    SendModeTestCommand(MGR_CMD_MID, MGR_SET_MODE_CC, sizeof(MGR_U8_cmd_t), MGR_SCIENCE_MODE, MGR_CMD_SETMODE_ERR_EID);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_REBOOT_MODE);
}

void Test_MGR_ReportHousekeeping(void)
{
    /*
     * Test Case For:
     * void MGR_ReportHousekeeping()
     */
    CFE_MSG_Message_t *MsgSend;
    CFE_MSG_Message_t *MsgTimestamp;
    CFE_SB_MsgId_t     MsgId = CFE_SB_ValueToMsgId(MGR_REQ_HK_TLM);

    /* Set message id to return so MGR_Housekeeping will be called */
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &MsgId, sizeof(MsgId), false);

    /* Set up to capture send message address */
    UT_SetDataBuffer(UT_KEY(CFE_SB_TransmitMsg), &MsgSend, sizeof(MsgSend), false);

    /* Set up to capture timestamp message address */
    UT_SetDataBuffer(UT_KEY(CFE_SB_TimeStampMsg), &MsgTimestamp, sizeof(MsgTimestamp), false);

    /* Call unit under test, NULL pointer confirms command access is through APIs */
    MGR_ReportHousekeeping();

    /* Confirm message sent*/
    UtAssert_UINT32_EQ(UT_GetStubCount(UT_KEY(CFE_SB_TransmitMsg)), 2);
    UtAssert_True(MsgSend == &MGR_AppData.HkTelemetryPkt.TlmHeader.Msg,
                  "CFE_SB_TransmitMsg() address matches expected");

    /* Confirm timestamp msg address */
    UtAssert_UINT32_EQ(UT_GetStubCount(UT_KEY(CFE_SB_TimeStampMsg)), 2);
    UtAssert_True(MsgTimestamp == &MGR_AppData.HkTelemetryPkt.TlmHeader.Msg,
                  "CFE_SB_TimeStampMsg() address matches expected");
}

static int32 CaptureWatchdogReply(void *UserObj, int32 StubRetcode, uint32 CallCount, const UT_StubContext_t *Context)
{
    const CFE_MSG_Message_t *msg = UT_Hook_GetArgValueByName(Context, "MsgPtr", const CFE_MSG_Message_t *);
    const MGR_WatchdogAck_tlm_t *ack = (const MGR_WatchdogAck_tlm_t *)msg;

    *(uint32 *)UserObj = ack->Challenge;
    return StubRetcode;
}

static void SendWatchdogRequest(MGR_WatchdogReq_cmd_t *request, CFE_MSG_Size_t size, CFE_MSG_FcnCode_t code,
                                bool checksum)
{
    CFE_SB_MsgId_t mid = CFE_SB_ValueToMsgId(MGR_WATCHDOG_REQ_MID);

    MGR_AppData.MsgPtr = CFE_MSG_PTR(request->CmdHeader);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &mid, sizeof(mid), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &size, sizeof(size), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &code, sizeof(code), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_ValidateChecksum), &checksum, sizeof(checksum), false);
    MGR_ProcessCommandPacket();
    /* Early rejections can leave these temporary stub buffers unread. */
    UT_ResetState(UT_KEY(CFE_MSG_GetMsgId));
    UT_ResetState(UT_KEY(CFE_MSG_GetSize));
    UT_ResetState(UT_KEY(CFE_MSG_GetFcnCode));
    UT_ResetState(UT_KEY(CFE_MSG_ValidateChecksum));
}

void Test_MGR_WatchdogProgress(void)
{
    MGR_WatchdogReq_cmd_t request = {.Challenge = 0x12345678};
    uint32 challenge = 0;

    MGR_AppData.HkTelemetryPkt.SpacecraftMode = MGR_SAFE_MODE;
    MGR_AppData.ModeConfig.SpacecraftMode = 0;
    MGR_AppData.ModeConfig.Failed = 0;
    UT_SetHookFunction(UT_KEY(CFE_SB_TransmitMsg), CaptureWatchdogReply, &challenge);

    SendWatchdogRequest(&request, sizeof(request), 0, true);
    MGR_AppData.ModeConfig.SpacecraftMode = MGR_SAFE_MODE;
    MGR_AppData.ModeConfig.Failed = MGR_CFG_PAY_LINK;
    SendWatchdogRequest(&request, sizeof(request), 0, true);
    MGR_AppData.ModeConfig.Failed = 0;
    SendWatchdogRequest(&request, sizeof(request) - 1, 0, true);
    SendWatchdogRequest(&request, sizeof(request), 1, true);
    SendWatchdogRequest(&request, sizeof(request), 0, false);
    UtAssert_UINT32_EQ(UT_GetStubCount(UT_KEY(CFE_SB_TransmitMsg)), 0);

    SendWatchdogRequest(&request, sizeof(request), 0, true);
    UtAssert_UINT32_EQ(UT_GetStubCount(UT_KEY(CFE_SB_TransmitMsg)), 1);
    UtAssert_UINT32_EQ(challenge, request.Challenge);
    UtAssert_UINT32_EQ(UT_GetStubCount(UT_KEY(OS_OpenCreate)), 0);
    UtAssert_UINT32_EQ(UT_GetStubCount(UT_KEY(OS_write)), 0);
    UtAssert_UINT8_EQ(MGR_AppData.HkTelemetryPkt.SpacecraftMode, MGR_SAFE_MODE);
    MGR_AppData.MsgPtr = NULL;
}

void Test_MGR_VerifyCmdLength(void)
{
    /*
     * Test Case For:
     * bool MGR_VerifyCmdLength
     */
    UT_CheckEvent_t   EventTest;
    size_t            size    = 1;
    CFE_MSG_FcnCode_t fcncode = 2;
    CFE_SB_MsgId_t    msgid   = CFE_SB_ValueToMsgId(MGR_CMD_MID);

    /*
     * test a match case
     */
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &size, sizeof(size), false);
    UT_CheckEvent_Setup(&EventTest, MGR_LEN_ERR_EID, NULL);

    MGR_VerifyCmdLength(NULL, size);

    /*
     * Confirm that the event was NOT generated
     */
    UtAssert_True(EventTest.MatchCount == 0, "MGR_LEN_ERR_EID NOT generated (%u)", (unsigned int)EventTest.MatchCount);

    /*
     * test a mismatch case
     */
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &size, sizeof(size), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetMsgId), &msgid, sizeof(msgid), false);
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetFcnCode), &fcncode, sizeof(fcncode), false);
    UT_CheckEvent_Setup(&EventTest, MGR_LEN_ERR_EID, NULL);
    MGR_VerifyCmdLength(NULL, size + 1);

    /*
     * Confirm that the event WAS generated
     */
    UtAssert_True(EventTest.MatchCount == 1, "MGR_LEN_ERR_EID generated (%u)", (unsigned int)EventTest.MatchCount);
}

/*
 * Setup function prior to every test
 */
void Mgr_UT_Setup(void)
{
    UT_ResetState(0);
    memset(&MGR_AppData, 0, sizeof(MGR_AppData));
}

/*
 * Teardown function after every test
 */
void Mgr_UT_TearDown(void) {}

/*
 * Register the test cases to execute with the unit test tool
 */
void UtTest_Setup(void)
{
    ADD_TEST(MGR_AppMain);
    ADD_TEST(MGR_AppInit);
    ADD_TEST(MGR_ProcessCommandPacket);
    ADD_TEST(MGR_ProcessGroundCommand);
    ADD_TEST(MGR_SafeModeLatch);
    ADD_TEST(MGR_ModeConfig);
    ADD_TEST(MGR_ExperimentInterlock);
#if MGR_CFG_NOS3_MODE_OUTPUTS
    ADD_TEST(MGR_ExperimentTransitions);
    ADD_TEST(MGR_DetumbleTransitions);
#endif
    ADD_TEST(MGR_RestoreSafeModeLatch);
    ADD_TEST(MGR_SelectBootMode);
    ADD_TEST(MGR_SaveSafeModeFailure);
    ADD_TEST(MGR_ReportHousekeeping);
    ADD_TEST(MGR_WatchdogProgress);
    ADD_TEST(MGR_VerifyCmdLength);
    ADD_TEST(MGR_ProcessTelemetryRequest);
}
