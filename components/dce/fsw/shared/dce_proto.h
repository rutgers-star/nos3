/*******************************************************************************
** File: dce_proto.h
**
** Purpose:
**   Vendor-neutral interface between the DCE cFS app and the DCE serial
**   protocol layer.
**
**   Two implementations exist:
**     - dce-protocol (private submodule at fsw/dce-protocol). It encodes the
**       BCT DCE Gen 3 and Gen 4 protocols. The BCT interface documents are
**       proprietary and export-controlled, so none of their content
**       (opcodes, addresses, framing, scaling) may appear in this public
**       repository, including in this header.
**     - dce_proto_unavailable.c, built when the submodule is absent. Every
**       call reports DCE_PROTO_ERR_UNAVAILABLE.
**
**   The layer is pure C99: no cFS, OSAL or operating-system calls. It turns
**   requests into bytes and bytes into typed telemetry.
**
*******************************************************************************/
#ifndef DCE_PROTO_H
#define DCE_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DCE_PROTO_MAX_WHEELS 4u

/* Longest host-to-DCE request any encoder produces, in bytes. */
#define DCE_PROTO_MAX_REQUEST 64u

/* Decoder receive buffer, large enough for the longest reply. */
#define DCE_PROTO_RX_BUF 1024u

typedef enum
{
    DCE_PROTO_GEN3 = 3,
    DCE_PROTO_GEN4 = 4
} DCE_Proto_Gen_t;

typedef enum
{
    DCE_PROTO_OK          = 0,
    DCE_PROTO_NEED_MORE   = 1,  /* Decoder: no complete reply yet */
    DCE_PROTO_REPLY_READY = 2,  /* Decoder: a reply was decoded into the output */
    DCE_PROTO_ERR_ARG     = -1, /* Argument out of range or NULL */
    DCE_PROTO_ERR_BUFFER  = -2, /* Output buffer too small */
    DCE_PROTO_ERR_UNSUPPORTED = -3, /* Not available on this DCE generation */
    DCE_PROTO_ERR_UNAVAILABLE = -4, /* Protocol layer not built in */
    DCE_PROTO_ERR_CRC         = -5, /* Reply failed its check value */
    DCE_PROTO_ERR_FRAME       = -6  /* Reply framing did not match the request */
} DCE_Proto_Status_t;

/* Commanded wheel operating mode. */
typedef enum
{
    DCE_PROTO_WHEEL_IDLE     = 0, /* Windings isolated, wheel coasts */
    DCE_PROTO_WHEEL_EXTERNAL = 1  /* Wheel follows host speed, torque or PWM commands */
} DCE_Proto_WheelMode_t;

/* Wheel operating mode reported by the DCE. */
typedef enum
{
    DCE_PROTO_OPMODE_IDLE     = 0,
    DCE_PROTO_OPMODE_INTERNAL = 1,
    DCE_PROTO_OPMODE_EXTERNAL = 2,
    DCE_PROTO_OPMODE_UNKNOWN  = 255
} DCE_Proto_OpMode_t;

/* Wheel control loop reported by the DCE. */
typedef enum
{
    DCE_PROTO_CTRL_TORQUE  = 0,
    DCE_PROTO_CTRL_SPEED   = 1,
    DCE_PROTO_CTRL_PWM     = 2,
    DCE_PROTO_CTRL_UNKNOWN = 255
} DCE_Proto_CtrlMode_t;

/* What a read request asks for, and so what the decoder expects back. */
typedef enum
{
    DCE_PROTO_READ_NONE = 0,
    DCE_PROTO_READ_PING = 1, /* Short read that proves the DCE answers */
    DCE_PROTO_READ_TLM  = 2  /* Wheel and command-status telemetry */
} DCE_Proto_ReadKind_t;

/* Telemetry in engineering units. Index 0 is wheel 1. */
typedef struct
{
    float   meas_speed_rpm[DCE_PROTO_MAX_WHEELS];
    float   cmd_speed_rpm[DCE_PROTO_MAX_WHEELS];
    float   cmd_torque_nm[DCE_PROTO_MAX_WHEELS];
    float   current_a[DCE_PROTO_MAX_WHEELS];
    float   motor_temp_c[DCE_PROTO_MAX_WHEELS];
    uint8_t op_mode[DCE_PROTO_MAX_WHEELS];     /* DCE_Proto_OpMode_t */
    uint8_t ctrl_mode[DCE_PROTO_MAX_WHEELS];   /* DCE_Proto_CtrlMode_t */
    uint8_t motor_fault[DCE_PROTO_MAX_WHEELS]; /* 1 = the DCE reports a motor fault */
    float   motor_bus_v;
    uint32_t dce_time_us;        /* DCE wheel time tag */
    uint8_t  cmd_accept_count;   /* Rolls over at 255 */
    uint8_t  cmd_reject_count;   /* Rolls over at 255 */
    uint8_t  last_reject_status; /* Raw DCE reject code, for the ground to look up */
    bool     layout_ok;          /* The DCE reports the telemetry layout this layer decodes */
} DCE_Proto_Tlm_t;

typedef struct
{
    DCE_Proto_ReadKind_t kind;
    bool                 ping_ok; /* READ_PING: the DCE returned its fixed identification value */
    DCE_Proto_Tlm_t      tlm;     /* READ_TLM only */
} DCE_Proto_Reply_t;

/*
** Streaming reply decoder. The struct is public only so callers can allocate
** it statically. Callers may read the three counters; every other field
** belongs to the protocol layer, and aux means whatever a generation needs.
*/
typedef struct
{
    DCE_Proto_Gen_t      gen;
    DCE_Proto_ReadKind_t expect;      /* Armed by DCE_Proto_EncodeRead */
    uint16_t             have;        /* Bytes collected in buf */
    uint32_t             aux[4];      /* Generation-specific state */
    uint8_t              buf[DCE_PROTO_RX_BUF];
    uint32_t             bad_check;   /* Replies that failed their check value */
    uint32_t             bad_frame;   /* Replies with bad framing */
    uint32_t             unexpected;  /* Bytes received while no reply was expected */
} DCE_Proto_Decoder_t;

/*
** Link parameters for a generation. Return 0 if the generation is not
** supported by this build.
*/
uint32_t DCE_Proto_BaudRate(DCE_Proto_Gen_t gen);
uint32_t DCE_Proto_MinGapUs(DCE_Proto_Gen_t gen);    /* Minimum spacing between requests */
float    DCE_Proto_MaxSpeedRpm(DCE_Proto_Gen_t gen); /* Largest representable speed command */
float    DCE_Proto_MaxTorqueNm(DCE_Proto_Gen_t gen); /* Largest representable torque command */

/* DCE_PROTO_OK if this build can talk to that generation. */
int32_t DCE_Proto_Supported(DCE_Proto_Gen_t gen);

/* Command kinds, for DCE_Proto_SingleWheelMask */
typedef enum
{
    DCE_PROTO_CMD_MODE   = 0,
    DCE_PROTO_CMD_SPEED  = 1,
    DCE_PROTO_CMD_TORQUE = 2,
    DCE_PROTO_CMD_PWM    = 3
} DCE_Proto_Cmd_t;

/*
** Wheels a single-wheel command of this kind can address, as a bit mask
** (bit 0 = wheel 1). Wheel 0 (all wheels) is always accepted. The encoder
** returns DCE_PROTO_ERR_ARG for a single wheel outside this mask.
*/
uint8_t DCE_Proto_SingleWheelMask(DCE_Proto_Gen_t gen, DCE_Proto_Cmd_t cmd);

/*
** Encoders. Each writes one complete host-to-DCE request into buf and
** returns its length in bytes (> 0), or a negative DCE_Proto_Status_t.
** Wheel numbers are 1..DCE_PROTO_MAX_WHEELS, with 0 meaning all wheels.
** Arrays hold one value per wheel, index 0 = wheel 1. With a nonzero wheel
** selector only that wheel's slot takes effect; the DCE leaves the other
** wheels in their current control mode. Some generations accept fewer
** wheels in some commands and return DCE_PROTO_ERR_ARG beyond that.
*/
int32_t DCE_Proto_EncodeNoop(DCE_Proto_Gen_t gen, uint8_t *buf, size_t cap);
int32_t DCE_Proto_EncodeWheelMode(DCE_Proto_Gen_t gen, uint8_t wheel, DCE_Proto_WheelMode_t mode, uint8_t *buf,
                                  size_t cap);
int32_t DCE_Proto_EncodeWheelSpeed(DCE_Proto_Gen_t gen, uint8_t wheel, const float rpm[DCE_PROTO_MAX_WHEELS],
                                   uint8_t *buf, size_t cap);
int32_t DCE_Proto_EncodeWheelTorque(DCE_Proto_Gen_t gen, uint8_t wheel, const float torque_nm[DCE_PROTO_MAX_WHEELS],
                                    uint8_t *buf, size_t cap);
int32_t DCE_Proto_EncodeWheelPwm(DCE_Proto_Gen_t gen, uint8_t wheel, float duty, uint8_t *buf, size_t cap);
int32_t DCE_Proto_EncodeClearFault(DCE_Proto_Gen_t gen, uint8_t wheel, uint8_t *buf, size_t cap);

/*
** Encode a read request and arm the decoder for its reply. Any partial
** reply still in the decoder is discarded.
*/
int32_t DCE_Proto_EncodeRead(DCE_Proto_Gen_t gen, DCE_Proto_ReadKind_t kind, DCE_Proto_Decoder_t *dec, uint8_t *buf,
                             size_t cap);

/* Reset the decoder for a generation; clears its counters. */
void DCE_Proto_DecoderInit(DCE_Proto_Decoder_t *dec, DCE_Proto_Gen_t gen);

/* Disarm the decoder after a reply timeout, keeping its counters. */
void DCE_Proto_DecoderAbort(DCE_Proto_Decoder_t *dec);

/*
** Feed received bytes. *consumed reports how many were used; call again
** with the remainder after a reply or an error. Returns
** DCE_PROTO_REPLY_READY with *out filled, DCE_PROTO_NEED_MORE, or a
** negative error after which the decoder is disarmed.
*/
int32_t DCE_Proto_DecoderFeed(DCE_Proto_Decoder_t *dec, const uint8_t *data, size_t len, size_t *consumed,
                              DCE_Proto_Reply_t *out);

#ifdef __cplusplus
}
#endif

#endif /* DCE_PROTO_H */
