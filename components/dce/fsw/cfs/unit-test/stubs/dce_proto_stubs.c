/**
 * @file
 *
 * Stub implementations for the functions declared in dce_proto.h, in the
 * style of the cFS generated stubs. Tests set return values and handlers.
 */

#include "dce_proto.h"
#include "utgenstub.h"

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_BaudRate()
 * ----------------------------------------------------
 */
uint32_t DCE_Proto_BaudRate(DCE_Proto_Gen_t gen)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_BaudRate, uint32_t);

    UT_GenStub_AddParam(DCE_Proto_BaudRate, DCE_Proto_Gen_t, gen);

    UT_GenStub_Execute(DCE_Proto_BaudRate, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_BaudRate, uint32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_MinGapUs()
 * ----------------------------------------------------
 */
uint32_t DCE_Proto_MinGapUs(DCE_Proto_Gen_t gen)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_MinGapUs, uint32_t);

    UT_GenStub_AddParam(DCE_Proto_MinGapUs, DCE_Proto_Gen_t, gen);

    UT_GenStub_Execute(DCE_Proto_MinGapUs, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_MinGapUs, uint32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_MaxSpeedRpm()
 * ----------------------------------------------------
 */
float DCE_Proto_MaxSpeedRpm(DCE_Proto_Gen_t gen)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_MaxSpeedRpm, float);

    UT_GenStub_AddParam(DCE_Proto_MaxSpeedRpm, DCE_Proto_Gen_t, gen);

    UT_GenStub_Execute(DCE_Proto_MaxSpeedRpm, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_MaxSpeedRpm, float);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_MaxTorqueNm()
 * ----------------------------------------------------
 */
float DCE_Proto_MaxTorqueNm(DCE_Proto_Gen_t gen)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_MaxTorqueNm, float);

    UT_GenStub_AddParam(DCE_Proto_MaxTorqueNm, DCE_Proto_Gen_t, gen);

    UT_GenStub_Execute(DCE_Proto_MaxTorqueNm, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_MaxTorqueNm, float);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_Supported()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_Supported(DCE_Proto_Gen_t gen)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_Supported, int32_t);

    UT_GenStub_AddParam(DCE_Proto_Supported, DCE_Proto_Gen_t, gen);

    UT_GenStub_Execute(DCE_Proto_Supported, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_Supported, int32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_SingleWheelMask()
 * ----------------------------------------------------
 */
uint8_t DCE_Proto_SingleWheelMask(DCE_Proto_Gen_t gen, DCE_Proto_Cmd_t cmd)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_SingleWheelMask, uint8_t);

    UT_GenStub_AddParam(DCE_Proto_SingleWheelMask, DCE_Proto_Gen_t, gen);
    UT_GenStub_AddParam(DCE_Proto_SingleWheelMask, DCE_Proto_Cmd_t, cmd);

    UT_GenStub_Execute(DCE_Proto_SingleWheelMask, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_SingleWheelMask, uint8_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_EncodeNoop()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_EncodeNoop(DCE_Proto_Gen_t gen, uint8_t *buf, size_t cap)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_EncodeNoop, int32_t);

    UT_GenStub_AddParam(DCE_Proto_EncodeNoop, DCE_Proto_Gen_t, gen);
    UT_GenStub_AddParam(DCE_Proto_EncodeNoop, uint8_t *, buf);
    UT_GenStub_AddParam(DCE_Proto_EncodeNoop, size_t, cap);

    UT_GenStub_Execute(DCE_Proto_EncodeNoop, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_EncodeNoop, int32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_EncodeWheelMode()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_EncodeWheelMode(DCE_Proto_Gen_t gen, uint8_t wheel, DCE_Proto_WheelMode_t mode, uint8_t *buf, size_t cap)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_EncodeWheelMode, int32_t);

    UT_GenStub_AddParam(DCE_Proto_EncodeWheelMode, DCE_Proto_Gen_t, gen);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelMode, uint8_t, wheel);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelMode, DCE_Proto_WheelMode_t, mode);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelMode, uint8_t *, buf);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelMode, size_t, cap);

    UT_GenStub_Execute(DCE_Proto_EncodeWheelMode, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_EncodeWheelMode, int32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_EncodeWheelSpeed()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_EncodeWheelSpeed(DCE_Proto_Gen_t gen, uint8_t wheel, const float rpm[DCE_PROTO_MAX_WHEELS], uint8_t *buf, size_t cap)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_EncodeWheelSpeed, int32_t);

    UT_GenStub_AddParam(DCE_Proto_EncodeWheelSpeed, DCE_Proto_Gen_t, gen);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelSpeed, uint8_t, wheel);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelSpeed, const float *, rpm);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelSpeed, uint8_t *, buf);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelSpeed, size_t, cap);

    UT_GenStub_Execute(DCE_Proto_EncodeWheelSpeed, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_EncodeWheelSpeed, int32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_EncodeWheelTorque()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_EncodeWheelTorque(DCE_Proto_Gen_t gen, uint8_t wheel, const float torque_nm[DCE_PROTO_MAX_WHEELS], uint8_t *buf, size_t cap)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_EncodeWheelTorque, int32_t);

    UT_GenStub_AddParam(DCE_Proto_EncodeWheelTorque, DCE_Proto_Gen_t, gen);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelTorque, uint8_t, wheel);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelTorque, const float *, torque_nm);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelTorque, uint8_t *, buf);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelTorque, size_t, cap);

    UT_GenStub_Execute(DCE_Proto_EncodeWheelTorque, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_EncodeWheelTorque, int32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_EncodeWheelPwm()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_EncodeWheelPwm(DCE_Proto_Gen_t gen, uint8_t wheel, float duty, uint8_t *buf, size_t cap)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_EncodeWheelPwm, int32_t);

    UT_GenStub_AddParam(DCE_Proto_EncodeWheelPwm, DCE_Proto_Gen_t, gen);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelPwm, uint8_t, wheel);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelPwm, float, duty);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelPwm, uint8_t *, buf);
    UT_GenStub_AddParam(DCE_Proto_EncodeWheelPwm, size_t, cap);

    UT_GenStub_Execute(DCE_Proto_EncodeWheelPwm, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_EncodeWheelPwm, int32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_EncodeClearFault()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_EncodeClearFault(DCE_Proto_Gen_t gen, uint8_t wheel, uint8_t *buf, size_t cap)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_EncodeClearFault, int32_t);

    UT_GenStub_AddParam(DCE_Proto_EncodeClearFault, DCE_Proto_Gen_t, gen);
    UT_GenStub_AddParam(DCE_Proto_EncodeClearFault, uint8_t, wheel);
    UT_GenStub_AddParam(DCE_Proto_EncodeClearFault, uint8_t *, buf);
    UT_GenStub_AddParam(DCE_Proto_EncodeClearFault, size_t, cap);

    UT_GenStub_Execute(DCE_Proto_EncodeClearFault, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_EncodeClearFault, int32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_EncodeRead()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_EncodeRead(DCE_Proto_Gen_t gen, DCE_Proto_ReadKind_t kind, DCE_Proto_Decoder_t *dec, uint8_t *buf, size_t cap)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_EncodeRead, int32_t);

    UT_GenStub_AddParam(DCE_Proto_EncodeRead, DCE_Proto_Gen_t, gen);
    UT_GenStub_AddParam(DCE_Proto_EncodeRead, DCE_Proto_ReadKind_t, kind);
    UT_GenStub_AddParam(DCE_Proto_EncodeRead, DCE_Proto_Decoder_t *, dec);
    UT_GenStub_AddParam(DCE_Proto_EncodeRead, uint8_t *, buf);
    UT_GenStub_AddParam(DCE_Proto_EncodeRead, size_t, cap);

    UT_GenStub_Execute(DCE_Proto_EncodeRead, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_EncodeRead, int32_t);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_DecoderInit()
 * ----------------------------------------------------
 */
void DCE_Proto_DecoderInit(DCE_Proto_Decoder_t *dec, DCE_Proto_Gen_t gen)
{
    UT_GenStub_AddParam(DCE_Proto_DecoderInit, DCE_Proto_Decoder_t *, dec);
    UT_GenStub_AddParam(DCE_Proto_DecoderInit, DCE_Proto_Gen_t, gen);

    UT_GenStub_Execute(DCE_Proto_DecoderInit, Basic, NULL);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_DecoderAbort()
 * ----------------------------------------------------
 */
void DCE_Proto_DecoderAbort(DCE_Proto_Decoder_t *dec)
{
    UT_GenStub_AddParam(DCE_Proto_DecoderAbort, DCE_Proto_Decoder_t *, dec);

    UT_GenStub_Execute(DCE_Proto_DecoderAbort, Basic, NULL);
}

/*
 * ----------------------------------------------------
 * Generated stub function for DCE_Proto_DecoderFeed()
 * ----------------------------------------------------
 */
int32_t DCE_Proto_DecoderFeed(DCE_Proto_Decoder_t *dec, const uint8_t *data, size_t len, size_t *consumed, DCE_Proto_Reply_t *out)
{
    UT_GenStub_SetupReturnBuffer(DCE_Proto_DecoderFeed, int32_t);

    UT_GenStub_AddParam(DCE_Proto_DecoderFeed, DCE_Proto_Decoder_t *, dec);
    UT_GenStub_AddParam(DCE_Proto_DecoderFeed, const uint8_t *, data);
    UT_GenStub_AddParam(DCE_Proto_DecoderFeed, size_t, len);
    UT_GenStub_AddParam(DCE_Proto_DecoderFeed, size_t *, consumed);
    UT_GenStub_AddParam(DCE_Proto_DecoderFeed, DCE_Proto_Reply_t *, out);

    UT_GenStub_Execute(DCE_Proto_DecoderFeed, Basic, NULL);

    return UT_GenStub_GetReturnValue(DCE_Proto_DecoderFeed, int32_t);
}
