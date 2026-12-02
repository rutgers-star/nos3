#include "payload_if_app_coveragetest_common.h"

static void Test_PAYLOAD_IF_CompiledInhibit(void)
{
    MGR_Hk_tlm_t mgr = {0};
    size_t length = sizeof(mgr);
    const uint8 packet[] = {0x10, 0x10, 0xC0, 0x00, 0, 0, 0};

    UT_ResetState(0);
    PAYLOAD_IF_AppData.HkTelemetryPkt.DeviceEnabled = PAYLOAD_IF_DEVICE_DISABLED;
    mgr.SpacecraftMode = MGR_SCIENCE_MODE;
    PAYLOAD_IF_AppData.MsgPtr = (CFE_MSG_Message_t *)&mgr;
    UT_SetDataBuffer(UT_KEY(CFE_MSG_GetSize), &length, sizeof(length), false);
    PAYLOAD_IF_ProcessMgrHk();

    UtAssert_BOOL_FALSE(PAYLOAD_IF_AppData.ExperimentAllowed);
    UtAssert_STUB_COUNT(uart_init_port, 0);

    /* The compile-time gate also protects hardware entry points independently of cached mode. */
    PAYLOAD_IF_AppData.ExperimentAllowed = true;
    PAYLOAD_IF_Enable();
    PAYLOAD_IF_SendPacketToPayload(packet, sizeof(packet));
    PAYLOAD_IF_ReportDeviceTelemetry();
    UtAssert_INT32_EQ(PAYLOAD_IF_HandleDecodedFrame(), OS_ERROR);

    UtAssert_STUB_COUNT(uart_init_port, 0);
    UtAssert_STUB_COUNT(uart_write_port, 0);
    UtAssert_STUB_COUNT(CFE_SB_TransmitBuffer, 0);
    UtAssert_STUB_COUNT(CFE_SB_TransmitMsg, 0);

    PAYLOAD_IF_ReportHousekeeping();
    UtAssert_STUB_COUNT(CFE_SB_TransmitMsg, 1);
}

void UtTest_Setup(void)
{
    UtTest_Add(Test_PAYLOAD_IF_CompiledInhibit, NULL, NULL, "PAYLOAD_IF_CompiledInhibit");
}
