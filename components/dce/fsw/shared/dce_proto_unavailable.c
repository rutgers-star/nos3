/*******************************************************************************
** File: dce_proto_unavailable.c
**
** Purpose:
**   dce_proto.h implementation used when the private dce-protocol submodule
**   is not checked out. Every request reports DCE_PROTO_ERR_UNAVAILABLE, so
**   the DCE app builds and runs but refuses to enable the DCE.
**
*******************************************************************************/
#include <string.h>

#include "dce_proto.h"

uint32_t DCE_Proto_BaudRate(DCE_Proto_Gen_t gen)
{
    (void)gen;
    return 0u;
}

uint32_t DCE_Proto_MinGapUs(DCE_Proto_Gen_t gen)
{
    (void)gen;
    return 0u;
}

float DCE_Proto_MaxSpeedRpm(DCE_Proto_Gen_t gen)
{
    (void)gen;
    return 0.0f;
}

float DCE_Proto_MaxTorqueNm(DCE_Proto_Gen_t gen)
{
    (void)gen;
    return 0.0f;
}

int32_t DCE_Proto_Supported(DCE_Proto_Gen_t gen)
{
    (void)gen;
    return DCE_PROTO_ERR_UNAVAILABLE;
}

uint8_t DCE_Proto_SingleWheelMask(DCE_Proto_Gen_t gen, DCE_Proto_Cmd_t cmd)
{
    (void)gen;
    (void)cmd;
    return 0u;
}

int32_t DCE_Proto_EncodeNoop(DCE_Proto_Gen_t gen, uint8_t *buf, size_t cap)
{
    (void)gen;
    (void)buf;
    (void)cap;
    return DCE_PROTO_ERR_UNAVAILABLE;
}

int32_t DCE_Proto_EncodeWheelMode(DCE_Proto_Gen_t gen, uint8_t wheel, DCE_Proto_WheelMode_t mode, uint8_t *buf,
                                  size_t cap)
{
    (void)gen;
    (void)wheel;
    (void)mode;
    (void)buf;
    (void)cap;
    return DCE_PROTO_ERR_UNAVAILABLE;
}

int32_t DCE_Proto_EncodeWheelSpeed(DCE_Proto_Gen_t gen, uint8_t wheel, const float rpm[DCE_PROTO_MAX_WHEELS],
                                   uint8_t *buf, size_t cap)
{
    (void)gen;
    (void)wheel;
    (void)rpm;
    (void)buf;
    (void)cap;
    return DCE_PROTO_ERR_UNAVAILABLE;
}

int32_t DCE_Proto_EncodeWheelTorque(DCE_Proto_Gen_t gen, uint8_t wheel, const float torque_nm[DCE_PROTO_MAX_WHEELS],
                                    uint8_t *buf, size_t cap)
{
    (void)gen;
    (void)wheel;
    (void)torque_nm;
    (void)buf;
    (void)cap;
    return DCE_PROTO_ERR_UNAVAILABLE;
}

int32_t DCE_Proto_EncodeWheelPwm(DCE_Proto_Gen_t gen, uint8_t wheel, float duty, uint8_t *buf, size_t cap)
{
    (void)gen;
    (void)wheel;
    (void)duty;
    (void)buf;
    (void)cap;
    return DCE_PROTO_ERR_UNAVAILABLE;
}

int32_t DCE_Proto_EncodeClearFault(DCE_Proto_Gen_t gen, uint8_t wheel, uint8_t *buf, size_t cap)
{
    (void)gen;
    (void)wheel;
    (void)buf;
    (void)cap;
    return DCE_PROTO_ERR_UNAVAILABLE;
}

int32_t DCE_Proto_EncodeRead(DCE_Proto_Gen_t gen, DCE_Proto_ReadKind_t kind, DCE_Proto_Decoder_t *dec, uint8_t *buf,
                             size_t cap)
{
    (void)gen;
    (void)kind;
    (void)dec;
    (void)buf;
    (void)cap;
    return DCE_PROTO_ERR_UNAVAILABLE;
}

void DCE_Proto_DecoderInit(DCE_Proto_Decoder_t *dec, DCE_Proto_Gen_t gen)
{
    if (dec != NULL)
    {
        memset(dec, 0, sizeof(*dec));
        dec->gen = gen;
    }
}

void DCE_Proto_DecoderAbort(DCE_Proto_Decoder_t *dec)
{
    if (dec != NULL)
    {
        dec->expect = DCE_PROTO_READ_NONE;
        dec->have   = 0u;
    }
}

int32_t DCE_Proto_DecoderFeed(DCE_Proto_Decoder_t *dec, const uint8_t *data, size_t len, size_t *consumed,
                              DCE_Proto_Reply_t *out)
{
    (void)dec;
    (void)data;
    (void)out;
    if (consumed != NULL)
    {
        *consumed = len;
    }
    return DCE_PROTO_ERR_UNAVAILABLE;
}
