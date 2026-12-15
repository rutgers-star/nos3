/*******************************************************************************
** File: dce_wheels.h
**
** Purpose:
**   Wheel command logic for the DCE app: who may command the wheels, setpoint
**   ramping and limits, controller and torque-test timeouts, fault latches,
**   and which single request to send on each link cycle.
**
**   This module makes no cFS, OSAL or I/O calls. Callers pass a monotonic
**   time in milliseconds and hold the app mutex around every call.
**
*******************************************************************************/
#ifndef DCE_WHEELS_H
#define DCE_WHEELS_H

#include <stdbool.h>
#include <stdint.h>

#include "dce_proto.h"
#include "dce_tbl.h"

#define DCE_WHEELS_MAX DCE_PROTO_MAX_WHEELS

/* Who commands the wheels */
#define DCE_SOURCE_NONE       0u
#define DCE_SOURCE_GROUND     1u
#define DCE_SOURCE_CONTROLLER 2u

/* Per-wheel setpoint kind */
#define DCE_SETPT_IDLE   0u
#define DCE_SETPT_SPEED  1u
#define DCE_SETPT_TORQUE 2u

/* Latched fault reasons, a bit mask per wheel */
#define DCE_FAULT_OVERSPEED 0x01u
#define DCE_FAULT_MOTOR     0x02u
#define DCE_FAULT_LINK      0x04u

/* Last mode command sent to a wheel */
#define DCE_MODE_SENT_NONE     0u
#define DCE_MODE_SENT_IDLE     1u
#define DCE_MODE_SENT_EXTERNAL 2u

/* Events reported by DCE_Wheels_Step and DCE_Wheels_OnTlm */
#define DCE_WEV_FAULT_LATCHED   0x01u
#define DCE_WEV_CTRL_TIMEOUT    0x02u
#define DCE_WEV_TORQUE_TEST_END 0x04u
#define DCE_WEV_LAYOUT_BAD      0x08u
#define DCE_WEV_MODE_BLOCKED    0x10u /* A wheel needs EXTERNAL but cannot be addressed alone */

/* Command results */
#define DCE_WCMD_OK            0
#define DCE_WCMD_WRONG_SOURCE  1
#define DCE_WCMD_BAD_MASK      2
#define DCE_WCMD_OUT_OF_RANGE  3
#define DCE_WCMD_SAFE_INHIBIT  4
#define DCE_WCMD_FAULTED       5
#define DCE_WCMD_BAD_SOURCE    6
#define DCE_WCMD_UNSUPPORTED   7

typedef enum
{
    DCE_ACT_NONE   = 0,
    DCE_ACT_MODE   = 1,
    DCE_ACT_SPEED  = 2,
    DCE_ACT_TORQUE = 3
} DCE_ActKind_t;

/* One request for the link to encode and send. */
typedef struct
{
    DCE_ActKind_t         Kind;
    uint8_t               Wheel; /* 0 = all wheels, else 1..DCE_WHEELS_MAX */
    DCE_Proto_WheelMode_t Mode;  /* DCE_ACT_MODE */
    float                 Value[DCE_WHEELS_MAX]; /* RPM or Nm per wheel */
} DCE_Action_t;

typedef struct
{
    DCE_Config_t Cfg;
    uint8_t      ModeSel;   /* Wheels a single-wheel mode command can address (bit 0 = wheel 1) */
    uint8_t      TorqueSel; /* Wheels a single-wheel torque command can address */

    uint8_t  Source;
    uint8_t  Setpt[DCE_WHEELS_MAX];
    float    TargetRpm[DCE_WHEELS_MAX];
    float    CmdRpm[DCE_WHEELS_MAX]; /* Ramped setpoint actually sent */
    float    RampRpmPerSec[DCE_WHEELS_MAX];
    float    TorqueNm[DCE_WHEELS_MAX];
    uint32_t TorqueEndMs[DCE_WHEELS_MAX];
    uint8_t  Fault[DCE_WHEELS_MAX];

    uint32_t LastCtrlMs;
    bool     CtrlTimedOut;
    bool     SafeInhibit;

    bool            LinkStarted;
    bool            HaveTlm;
    uint32_t        LastGoodMs;
    DCE_Proto_Tlm_t Tlm;

    uint8_t  ModeSent[DCE_WHEELS_MAX];   /* DCE_MODE_SENT_*: last mode command to this wheel ... */
    uint32_t LastModeMs[DCE_WHEELS_MAX]; /* ... and when; the same mode is repeated only after ModeRetryMs */
    uint8_t  RoundRobin;
    bool     ModeBlocked[DCE_WHEELS_MAX];

    uint32_t CtrlTimeoutCount;
    uint32_t FaultLatchCount;
    uint32_t CtrlSaturationCount;
} DCE_Wheels_t;

/*
** Check a configuration. Returns 0 if valid, else the 1-based index of the
** first bad field in DCE_Config_t order. proto_max_rpm and proto_max_torque
** bound the limits when they are nonzero.
*/
int32_t DCE_Wheels_ValidateConfig(const DCE_Config_t *cfg, float proto_max_rpm, float proto_max_torque);

/*
** mode_sel and torque_sel come from DCE_Proto_SingleWheelMask. Single-wheel
** speed commands must reach every configured wheel; the caller checks that.
*/
void DCE_Wheels_Init(DCE_Wheels_t *w, const DCE_Config_t *cfg, uint8_t mode_sel, uint8_t torque_sel);
void DCE_Wheels_LinkStart(DCE_Wheels_t *w, uint32_t now_ms);

int32_t DCE_Wheels_SetSource(DCE_Wheels_t *w, uint8_t source, uint32_t now_ms);
int32_t DCE_Wheels_GroundSpeed(DCE_Wheels_t *w, uint8_t mask, const float rpm[DCE_WHEELS_MAX], float ramp_rpm_s);
int32_t DCE_Wheels_GroundTorque(DCE_Wheels_t *w, uint8_t mask, const float torque_nm[DCE_WHEELS_MAX],
                                uint16_t duration_s, uint32_t now_ms);
int32_t DCE_Wheels_ControllerSpeed(DCE_Wheels_t *w, uint8_t mask, const float rpm[DCE_WHEELS_MAX], uint32_t now_ms);
int32_t DCE_Wheels_Idle(DCE_Wheels_t *w, uint8_t mask);
int32_t DCE_Wheels_ClearFault(DCE_Wheels_t *w, uint8_t mask);
void    DCE_Wheels_SetSafe(DCE_Wheels_t *w, bool safe);

/* New telemetry from the DCE. Returns DCE_WEV_* flags. */
uint32_t DCE_Wheels_OnTlm(DCE_Wheels_t *w, const DCE_Proto_Tlm_t *tlm, uint32_t now_ms);

/* Advance timers and ramps and choose this cycle's request. Returns DCE_WEV_* flags. */
uint32_t DCE_Wheels_Step(DCE_Wheels_t *w, uint32_t now_ms, float dt_s, DCE_Action_t *act);

#endif /* DCE_WHEELS_H */
