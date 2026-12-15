/*******************************************************************************
** File: dce_msg.h
**
** Purpose:
**   DCE app commands and telemetry. Wheel arrays hold one value per wheel,
**   index 0 = wheel 1. A wheel mask has bit 0 for wheel 1.
**
*******************************************************************************/
#ifndef DCE_MSG_H
#define DCE_MSG_H

#include "cfe.h"

#define DCE_MSG_WHEELS 4

/*
** Ground command codes (DCE_CMD_MID)
*/
#define DCE_NOOP_CC           0
#define DCE_RESET_COUNTERS_CC 1
#define DCE_ENABLE_CC         2
#define DCE_DISABLE_CC        3
#define DCE_SET_SOURCE_CC     4
#define DCE_SET_SPEED_CC      5
#define DCE_HOLD_SPEED_CC     6
#define DCE_SET_TORQUE_CC     7
#define DCE_IDLE_CC           8
#define DCE_CLEAR_FAULT_CC    9
#define DCE_RAW_PWM_CC        10 /* Reserved for a bench-only raw PWM test; always rejected */

/* Housekeeping request command code (DCE_REQ_HK_MID) */
#define DCE_REQ_HK_TLM 0

/* Speed request command code (DCE_SPEED_REQ_MID) */
#define DCE_SPEED_REQ_CC 0

/* DCE_SET_SOURCE_CC values */
#define DCE_SOURCE_ARG_NONE       0
#define DCE_SOURCE_ARG_GROUND     1
#define DCE_SOURCE_ARG_CONTROLLER 2

typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
} __attribute__((packed)) DCE_NoArgs_cmd_t;

typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
    uint8                   Source; /* DCE_SOURCE_ARG_* */
} __attribute__((packed)) DCE_SetSource_cmd_t;

/* Manual speed: ramps at the table's MaxRampRpmPerSec */
typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
    uint8                   WheelMask;
    float                   Rpm[DCE_MSG_WHEELS];
} __attribute__((packed)) DCE_SetSpeed_cmd_t;

/* Constant speed: ramps to the targets at the given rate and holds them */
typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
    uint8                   WheelMask;
    float                   Rpm[DCE_MSG_WHEELS];
    float                   RampRpmPerSec;
} __attribute__((packed)) DCE_HoldSpeed_cmd_t;

/* Time-limited torque test; afterwards the wheel holds the speed it reached */
typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
    uint8                   WheelMask;
    uint16                  DurationSec;
    float                   TorqueMilliNm[DCE_MSG_WHEELS];
} __attribute__((packed)) DCE_SetTorque_cmd_t;

/* DCE_IDLE_CC and DCE_CLEAR_FAULT_CC */
typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
    uint8                   WheelMask;
} __attribute__((packed)) DCE_WheelMask_cmd_t;

typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
    uint8                   Wheel; /* 1..4 */
    float                   Duty;  /* -1..1 */
} __attribute__((packed)) DCE_RawPwm_cmd_t;

/*
** Wheel speed request from the attitude controller. Only wheels in the
** mask change; requests beyond the table's MaxRpm are saturated.
*/
typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
    uint8                   WheelMask;
    float                   Rpm[DCE_MSG_WHEELS];
} __attribute__((packed)) DCE_SpeedReq_cmd_t;

/*
** Housekeeping telemetry
*/
typedef struct
{
    CFE_MSG_TelemetryHeader_t TlmHeader;
    uint8                     CommandCount;
    uint8                     CommandErrorCount;
    uint8                     Enabled;
    uint8                     Source;         /* DCE_SOURCE_ARG_* */
    uint8                     Generation;     /* From the loaded table */
    uint8                     NumWheels;
    uint8                     SafeInhibit;    /* MGR reports Safe; wheels held idle */
    uint8                     ProtoAvailable; /* The private protocol layer is built in */
    uint8                     FaultLatched[DCE_MSG_WHEELS]; /* DCE_FAULT_* bits */
    uint8                     LastReplyOk;
    uint8                     DceAcceptCount;
    uint8                     DceRejectCount;
    uint8                     DceLastRejectStatus;
    uint32                    LinkCycles;
    uint32                    Writes;
    uint32                    WriteErrors;
    uint32                    EncodeErrors;
    uint32                    Reads;
    uint32                    RepliesOk;
    uint32                    ReplyTimeouts;
    uint32                    BadCheck;
    uint32                    BadFrame;
    uint32                    UnexpectedBytes;
    uint32                    LayoutBad;
    uint32                    CtrlRequests;
    uint32                    CtrlRejects;
    uint32                    CtrlSaturations;
    uint32                    CtrlTimeouts;
    uint32                    FaultLatches;
} __attribute__((packed)) DCE_Hk_tlm_t;

/*
** Wheel telemetry, published every link cycle
*/
typedef struct
{
    CFE_MSG_TelemetryHeader_t TlmHeader;
    uint32                    Cycle;
    uint32                    ObcMs;     /* busOBC monotonic time of this cycle */
    uint32                    DceTimeUs; /* DCE wheel time tag from the last good reply */
    uint8                     Source;
    uint8                     ReplyOk;   /* This cycle's telemetry read succeeded */
    uint8                     Setpt[DCE_MSG_WHEELS];   /* 0 idle, 1 speed, 2 torque */
    uint8                     OpMode[DCE_MSG_WHEELS];  /* DCE report: 0 idle, 1 internal, 2 external, 255 unknown */
    uint8                     CtrlMode[DCE_MSG_WHEELS]; /* DCE report: 0 torque, 1 speed, 2 PWM, 255 unknown */
    uint8                     MotorFault[DCE_MSG_WHEELS];
    uint8                     FaultLatched[DCE_MSG_WHEELS];
    float                     MeasRpm[DCE_MSG_WHEELS];
    float                     CmdRpm[DCE_MSG_WHEELS];    /* Ramped setpoint sent by the app */
    float                     TargetRpm[DCE_MSG_WHEELS]; /* Where the ramp is heading */
    float                     DceCmdRpm[DCE_MSG_WHEELS]; /* Speed command the DCE reports */
    float                     TorqueCmdNm[DCE_MSG_WHEELS];
    float                     CurrentA[DCE_MSG_WHEELS];
    float                     MotorTempC[DCE_MSG_WHEELS];
    float                     MotorBusV;
} __attribute__((packed)) DCE_Wheel_tlm_t;

#endif /* DCE_MSG_H */
