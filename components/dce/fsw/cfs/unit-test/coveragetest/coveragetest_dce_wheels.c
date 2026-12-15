/*******************************************************************************
** File: coveragetest_dce_wheels.c
**
** Purpose:
**   Tests for the DCE wheel command logic (src/dce_wheels.c): source
**   arbitration, limits, ramps, timeouts, fault latches and the choice of
**   request on each link cycle. Ends with a randomized check of the safety
**   invariants over long command sequences.
**
*******************************************************************************/
#include <float.h>
#include <math.h>
#include <string.h>

#include "utassert.h"
#include "uttest.h"
#include "utstubs.h"

#include "dce_wheels.h"

#define T0 1000u

static DCE_Config_t Cfg;
static DCE_Wheels_t W;

static void Setup(void)
{
    memset(&Cfg, 0, sizeof(Cfg));
    Cfg.Generation       = 3;
    Cfg.NumWheels        = 4;
    Cfg.PollHz           = 20;
    Cfg.CtrlTimeoutMs    = 500;
    Cfg.LinkTimeoutMs    = 1000;
    Cfg.ReplyTimeoutMs   = 60;
    Cfg.ModeRetryMs      = 500;
    Cfg.MaxTorqueTestSec = 30;
    Cfg.MaxRpm           = 3000.0f;
    Cfg.MaxRampRpmPerSec = 500.0f;
    Cfg.OverspeedRpm     = 3500.0f;
    Cfg.MaxTestTorqueNm  = 0.005f;
    DCE_Wheels_Init(&W, &Cfg, 0x0F, 0x0F);
}

static void Teardown(void) {}

/* A healthy telemetry frame: every wheel in the given mode at the given speed. */
static DCE_Proto_Tlm_t Tlm(DCE_Proto_OpMode_t mode, float rpm)
{
    DCE_Proto_Tlm_t t;
    unsigned        i;

    memset(&t, 0, sizeof(t));
    for (i = 0; i < DCE_WHEELS_MAX; i++)
    {
        t.op_mode[i]        = mode;
        t.ctrl_mode[i]      = DCE_PROTO_CTRL_SPEED;
        t.meas_speed_rpm[i] = rpm;
    }
    t.layout_ok = true;
    return t;
}

/* Link started at T0 with idle telemetry received. */
static void Live(float rpm)
{
    DCE_Proto_Tlm_t t = Tlm(DCE_PROTO_OPMODE_IDLE, rpm);

    DCE_Wheels_LinkStart(&W, T0);
    DCE_Wheels_OnTlm(&W, &t, T0);
}

/* Values in these tests are copied, not computed, so the tolerance only absorbs float formatting. */
static bool Feq(float a, float b)
{
    return fabsf(a - b) <= 1e-6f * (1.0f + fabsf(b));
}

/* ---------------------------------------------------------------- config */

static void Test_ValidateConfig(void)
{
    DCE_Config_t c;

    UtAssert_INT32_EQ(DCE_Wheels_ValidateConfig(&Cfg, 8000.0f, 0.1f), 0);
    UtAssert_INT32_EQ(DCE_Wheels_ValidateConfig(&Cfg, 0.0f, 0.0f), 0); /* 0 = no protocol bound */
    UtAssert_INT32_EQ(DCE_Wheels_ValidateConfig(NULL, 0.0f, 0.0f), 1);

#define BAD(field, value, expect)                                              \
    do                                                                         \
    {                                                                          \
        c       = Cfg;                                                         \
        c.field = value;                                                       \
        UtAssert_INT32_EQ(DCE_Wheels_ValidateConfig(&c, 8000.0f, 0.1f), expect); \
    } while (0)

    BAD(Generation, 2, 1);
    BAD(Generation, 5, 1);
    BAD(NumWheels, 0, 2);
    BAD(NumWheels, 5, 2);
    BAD(PollHz, 0, 3);
    BAD(PollHz, 51, 3);
    BAD(CtrlTimeoutMs, 49, 4);
    BAD(CtrlTimeoutMs, 10001, 4);
    BAD(LinkTimeoutMs, 99, 5);
    BAD(LinkTimeoutMs, 10001, 5);
    BAD(ReplyTimeoutMs, 4, 6);
    BAD(ReplyTimeoutMs, 501, 6);
    BAD(ModeRetryMs, 49, 7);
    BAD(ModeRetryMs, 5001, 7);
    BAD(MaxTorqueTestSec, 0, 8);
    BAD(MaxTorqueTestSec, 61, 8);
    BAD(MaxRpm, 0.0f, 10);
    BAD(MaxRpm, -1.0f, 10);
    BAD(MaxRpm, NAN, 10);
    BAD(MaxRpm, 8001.0f, 10);
    BAD(MaxRampRpmPerSec, 0.0f, 11);
    BAD(MaxRampRpmPerSec, 20001.0f, 11);
    BAD(MaxRampRpmPerSec, NAN, 11);
    BAD(OverspeedRpm, 3000.0f, 12); /* must exceed MaxRpm */
    BAD(OverspeedRpm, 8001.0f, 12);
    BAD(OverspeedRpm, NAN, 12);
    BAD(MaxTestTorqueNm, -0.001f, 13);
    BAD(MaxTestTorqueNm, 0.2f, 13);
    BAD(MaxTestTorqueNm, NAN, 13);
#undef BAD

    /* Generation 4 and the boundaries are accepted */
    c            = Cfg;
    c.Generation = 4;
    c.NumWheels  = 1;
    c.PollHz     = 50;
    UtAssert_INT32_EQ(DCE_Wheels_ValidateConfig(&c, 8000.0f, 0.1f), 0);
}

static void Test_Init(void)
{
    unsigned i;

    UtAssert_UINT8_EQ(W.Source, DCE_SOURCE_NONE);
    for (i = 0; i < DCE_WHEELS_MAX; i++)
    {
        UtAssert_UINT8_EQ(W.Setpt[i], DCE_SETPT_IDLE);
        UtAssert_UINT8_EQ(W.Fault[i], 0);
    }
    UtAssert_BOOL_FALSE(W.HaveTlm);
    UtAssert_BOOL_FALSE(W.LinkStarted);
}

/*
** A config that skipped validation must not reach past the four wheel slots:
** the wheel count is treated as four, so a fifth wheel does not exist.
*/
static void Test_Init_UnvalidatedWheelCount(void)
{
    DCE_Action_t act;
    float        rpm[DCE_WHEELS_MAX] = {100.0f, 100.0f, 100.0f, 100.0f};
    unsigned     i;

    Cfg.NumWheels = 200;
    DCE_Wheels_Init(&W, &Cfg, 0x0F, 0x0F);
    Live(0.0f);
    UtAssert_INT32_EQ(DCE_Wheels_ClearFault(&W, 0x10), DCE_WCMD_BAD_MASK);
    UtAssert_INT32_EQ(DCE_Wheels_ClearFault(&W, 0x0F), DCE_WCMD_OK);
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0), DCE_WCMD_OK);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x1F, rpm, 100.0f), DCE_WCMD_BAD_MASK);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x0F, rpm, 100.0f), DCE_WCMD_OK);
    for (i = 0; i < 8u; i++)
    {
        DCE_Wheels_Step(&W, T0 + 50u * (i + 1u), 0.05f, &act);
        UtAssert_True(act.Wheel <= DCE_WHEELS_MAX, "step %u addresses wheel %u", i, (unsigned)act.Wheel);
    }
    UtAssert_INT32_EQ(DCE_Wheels_Idle(&W, 0x0F), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Source, DCE_SOURCE_NONE);
}

/* ---------------------------------------------------------------- source */

static void Test_SetSource(void)
{
    unsigned i;

    Live(1234.0f);
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, 7, T0), DCE_WCMD_BAD_SOURCE);
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Source, DCE_SOURCE_GROUND);
    for (i = 0; i < DCE_WHEELS_MAX; i++)
    {
        /* Taking the wheels holds the speed they have, so nothing jumps */
        UtAssert_UINT8_EQ(W.Setpt[i], DCE_SETPT_SPEED);
        UtAssert_True(Feq(W.CmdRpm[i], 1234.0f) && Feq(W.TargetRpm[i], 1234.0f), "wheel %u holds 1234 rpm", i + 1);
    }

    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_NONE, T0), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Source, DCE_SOURCE_NONE);
    for (i = 0; i < DCE_WHEELS_MAX; i++)
    {
        UtAssert_UINT8_EQ(W.Setpt[i], DCE_SETPT_IDLE);
    }
}

static void Test_SetSource_NoTlmHoldsZero(void)
{
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0), DCE_WCMD_OK);
    UtAssert_True(Feq(W.CmdRpm[0], 0.0f), "without telemetry the hold speed is 0");
}

static void Test_SetSource_ClampsMeasured(void)
{
    Live(-3200.0f); /* above MaxRpm, below OverspeedRpm */
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_CONTROLLER, T0), DCE_WCMD_OK);
    UtAssert_True(Feq(W.CmdRpm[0], -3000.0f), "hold speed clamped to -MaxRpm");
}

static void Test_SetSource_FaultsAndSafe(void)
{
    unsigned i;

    Live(0.0f);
    DCE_Wheels_SetSafe(&W, true);
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0), DCE_WCMD_SAFE_INHIBIT);
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_NONE, T0), DCE_WCMD_OK); /* NONE always allowed */
    DCE_Wheels_SetSafe(&W, false);

    W.Fault[1] = DCE_FAULT_MOTOR;
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_SPEED);
    UtAssert_UINT8_EQ(W.Setpt[1], DCE_SETPT_IDLE); /* faulted wheel stays idle */

    for (i = 0; i < DCE_WHEELS_MAX; i++)
    {
        W.Fault[i] = DCE_FAULT_LINK;
    }
    DCE_Wheels_SetSource(&W, DCE_SOURCE_NONE, T0);
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0), DCE_WCMD_FAULTED);
    UtAssert_UINT8_EQ(W.Source, DCE_SOURCE_NONE);
}

/* ---------------------------------------------------------------- ground speed */

static void Test_GroundSpeed_Checks(void)
{
    float rpm[4] = {100.0f, 200.0f, 300.0f, 400.0f};

    Live(0.0f);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x1, rpm, 100.0f), DCE_WCMD_WRONG_SOURCE);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_CONTROLLER, T0);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x1, rpm, 100.0f), DCE_WCMD_WRONG_SOURCE);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);

    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x0, rpm, 100.0f), DCE_WCMD_BAD_MASK);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x10, rpm, 100.0f), DCE_WCMD_BAD_MASK);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x1, rpm, 0.0f), DCE_WCMD_OUT_OF_RANGE);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x1, rpm, 501.0f), DCE_WCMD_OUT_OF_RANGE);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x1, rpm, NAN), DCE_WCMD_OUT_OF_RANGE);

    rpm[2] = 3000.5f;
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x4, rpm, 100.0f), DCE_WCMD_OUT_OF_RANGE);
    UtAssert_True(Feq(W.TargetRpm[0], 0.0f), "a rejected command changes nothing");
    rpm[2] = NAN;
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x4, rpm, 100.0f), DCE_WCMD_OUT_OF_RANGE);
    rpm[2] = INFINITY;
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x4, rpm, 100.0f), DCE_WCMD_OUT_OF_RANGE);
    /* An out-of-range value for an unmasked wheel is ignored */
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x3, rpm, 100.0f), DCE_WCMD_OK);
    UtAssert_True(Feq(W.TargetRpm[0], 100.0f) && Feq(W.TargetRpm[1], 200.0f) && Feq(W.TargetRpm[2], 0.0f),
                  "only masked wheels change");
}

static void Test_GroundSpeed_ThreeWheels(void)
{
    float rpm[4] = {1.0f, 2.0f, 3.0f, 4.0f};

    Cfg.NumWheels = 3;
    DCE_Wheels_Init(&W, &Cfg, 0x0F, 0x0F);
    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    UtAssert_UINT8_EQ(W.Setpt[3], DCE_SETPT_IDLE); /* unconfigured wheel never taken */
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x8, rpm, 100.0f), DCE_WCMD_BAD_MASK);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x7, rpm, 100.0f), DCE_WCMD_OK);
}

static void Test_GroundSpeed_Faulted(void)
{
    float rpm[4] = {100.0f, 100.0f, 100.0f, 100.0f};

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    W.Fault[0] = DCE_FAULT_OVERSPEED;
    DCE_Wheels_Idle(&W, 0x1);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x1, rpm, 100.0f), DCE_WCMD_FAULTED);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_IDLE);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x3, rpm, 100.0f), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_IDLE);
    UtAssert_True(Feq(W.TargetRpm[1], 100.0f), "healthy wheel follows");
}

static void Test_GroundSpeed_RevivesIdledWheel(void)
{
    float rpm[4] = {500.0f, 0.0f, 0.0f, 0.0f};

    Live(800.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    DCE_Wheels_Idle(&W, 0x1);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_IDLE);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0x1, rpm, 100.0f), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_SPEED);
    UtAssert_True(Feq(W.CmdRpm[0], 800.0f), "restarts from measured speed, not 0");
}

/* ---------------------------------------------------------------- ramps */

static void Test_Ramp(void)
{
    float        rpm[4] = {100.0f, -60.0f, 0.0f, 10.0f};
    DCE_Action_t act;
    unsigned     k;

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    UtAssert_INT32_EQ(DCE_Wheels_GroundSpeed(&W, 0xF, rpm, 400.0f), DCE_WCMD_OK);

    DCE_Wheels_Step(&W, T0 + 50u, 0.05f, &act); /* 400 rpm/s * 0.05 s = 20 rpm */
    UtAssert_True(fabsf(W.CmdRpm[0] - 20.0f) < 1e-4f, "wheel 1 ramps +20 (got %f)", (double)W.CmdRpm[0]);
    UtAssert_True(fabsf(W.CmdRpm[1] + 20.0f) < 1e-4f, "wheel 2 ramps -20 (got %f)", (double)W.CmdRpm[1]);
    UtAssert_True(Feq(W.CmdRpm[2], 0.0f), "wheel 3 already at target");
    UtAssert_True(Feq(W.CmdRpm[3], 10.0f), "wheel 4 reaches a near target exactly");

    DCE_Wheels_Step(&W, T0 + 50u, 0.0f, &act);
    UtAssert_True(fabsf(W.CmdRpm[0] - 20.0f) < 1e-4f, "dt 0 does not move the ramp");

    for (k = 0; k < 10; k++)
    {
        DCE_Wheels_Step(&W, T0 + 100u + 50u * k, 0.05f, &act);
    }
    UtAssert_True(Feq(W.CmdRpm[0], 100.0f), "wheel 1 settles exactly on target");
    UtAssert_True(Feq(W.CmdRpm[1], -60.0f), "wheel 2 settles exactly on target");
}

/* ---------------------------------------------------------------- torque test */

static void Test_GroundTorque(void)
{
    float           nm[4] = {0.002f, -0.005f, 0.0f, 0.0f};
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;
    uint32_t        ev;

    Live(0.0f);
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x1, nm, 5, T0), DCE_WCMD_WRONG_SOURCE);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x0, nm, 5, T0), DCE_WCMD_BAD_MASK);
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x1, nm, 0, T0), DCE_WCMD_OUT_OF_RANGE);
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x1, nm, 31, T0), DCE_WCMD_OUT_OF_RANGE);
    nm[0] = 0.0051f;
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x1, nm, 5, T0), DCE_WCMD_OUT_OF_RANGE);
    nm[0] = NAN;
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x1, nm, 5, T0), DCE_WCMD_OUT_OF_RANGE);
    nm[0] = 0.002f;

    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x3, nm, 5, T0), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_TORQUE);
    UtAssert_UINT8_EQ(W.Setpt[1], DCE_SETPT_TORQUE);
    UtAssert_UINT8_EQ(W.Setpt[2], DCE_SETPT_SPEED);

    /* Still running 1 ms before the end */
    t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 700.0f);
    DCE_Wheels_OnTlm(&W, &t, T0 + 4999u);
    ev = DCE_Wheels_Step(&W, T0 + 4999u, 0.05f, &act);
    UtAssert_UINT32_EQ(ev & DCE_WEV_TORQUE_TEST_END, 0);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_TORQUE);

    /* At the end the wheel holds the speed it reached */
    DCE_Wheels_OnTlm(&W, &t, T0 + 5000u);
    ev = DCE_Wheels_Step(&W, T0 + 5000u, 0.0f, &act);
    UtAssert_BITMASK_SET(ev, DCE_WEV_TORQUE_TEST_END);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_SPEED);
    UtAssert_True(Feq(W.CmdRpm[0], 700.0f) && Feq(W.TargetRpm[0], 700.0f), "holds 700 rpm");
    UtAssert_True(Feq(W.TorqueNm[0], 0.0f), "torque cleared");
}

static void Test_GroundTorque_ClockWrap(void)
{
    float        nm[4] = {0.001f, 0.0f, 0.0f, 0.0f};
    DCE_Action_t act;
    uint32_t     start = 0xFFFFF000u; /* 4096 ms before the millisecond clock wraps */

    DCE_Proto_Tlm_t t     = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);

    DCE_Wheels_LinkStart(&W, start);
    DCE_Wheels_OnTlm(&W, &t, start);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, start);
    DCE_Wheels_GroundTorque(&W, 0x1, nm, 10, start);
    DCE_Wheels_OnTlm(&W, &t, start + 5000u);
    DCE_Wheels_Step(&W, start + 5000u, 0.0f, &act); /* wrapped, not yet over */
    UtAssert_UINT8_EQ(W.Fault[0], 0);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_TORQUE);
    DCE_Wheels_OnTlm(&W, &t, start + 10000u);
    DCE_Wheels_Step(&W, start + 10000u, 0.0f, &act);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_SPEED);
}

/* ---------------------------------------------------------------- controller */

static void Test_ControllerSpeed(void)
{
    float rpm[4] = {100.0f, 5000.0f, -5000.0f, 0.0f};

    Live(0.0f);
    UtAssert_INT32_EQ(DCE_Wheels_ControllerSpeed(&W, 0xF, rpm, T0), DCE_WCMD_WRONG_SOURCE);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    UtAssert_INT32_EQ(DCE_Wheels_ControllerSpeed(&W, 0xF, rpm, T0), DCE_WCMD_WRONG_SOURCE);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_CONTROLLER, T0);
    UtAssert_INT32_EQ(DCE_Wheels_ControllerSpeed(&W, 0x0, rpm, T0), DCE_WCMD_BAD_MASK);

    UtAssert_INT32_EQ(DCE_Wheels_ControllerSpeed(&W, 0xF, rpm, T0 + 10u), DCE_WCMD_OK);
    UtAssert_True(Feq(W.TargetRpm[0], 100.0f), "in range passes");
    UtAssert_True(Feq(W.TargetRpm[1], 3000.0f), "saturated high");
    UtAssert_True(Feq(W.TargetRpm[2], -3000.0f), "saturated low");
    UtAssert_UINT32_EQ(W.CtrlSaturationCount, 2);
    UtAssert_UINT32_EQ(W.LastCtrlMs, T0 + 10u);

    rpm[3] = NAN;
    UtAssert_INT32_EQ(DCE_Wheels_ControllerSpeed(&W, 0x8, rpm, T0), DCE_WCMD_OUT_OF_RANGE);
    rpm[3] = INFINITY;
    UtAssert_INT32_EQ(DCE_Wheels_ControllerSpeed(&W, 0x8, rpm, T0), DCE_WCMD_OUT_OF_RANGE);
}

static void Test_ControllerCannotReviveIdle(void)
{
    float rpm[4] = {100.0f, 100.0f, 100.0f, 100.0f};

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_CONTROLLER, T0);
    DCE_Wheels_Idle(&W, 0x2);
    UtAssert_INT32_EQ(DCE_Wheels_ControllerSpeed(&W, 0xF, rpm, T0), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Setpt[1], DCE_SETPT_IDLE);
    UtAssert_True(Feq(W.TargetRpm[1], 0.0f), "idled wheel ignores the controller");
    UtAssert_True(Feq(W.TargetRpm[0], 100.0f), "others follow");
}

static void Test_ControllerTimeout(void)
{
    float           rpm[4] = {900.0f, 900.0f, 900.0f, 900.0f};
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;
    uint32_t        ev;

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_CONTROLLER, T0);
    DCE_Wheels_ControllerSpeed(&W, 0xF, rpm, T0);

    t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 250.0f);
    DCE_Wheels_OnTlm(&W, &t, T0 + 500u);
    ev = DCE_Wheels_Step(&W, T0 + 500u, 0.0f, &act);
    UtAssert_UINT32_EQ(ev & DCE_WEV_CTRL_TIMEOUT, 0); /* exactly the timeout is still fine */
    UtAssert_True(Feq(W.TargetRpm[0], 900.0f), "still following");

    DCE_Wheels_OnTlm(&W, &t, T0 + 501u);
    ev = DCE_Wheels_Step(&W, T0 + 501u, 0.0f, &act);
    UtAssert_BITMASK_SET(ev, DCE_WEV_CTRL_TIMEOUT);
    UtAssert_True(Feq(W.TargetRpm[0], 250.0f) && Feq(W.CmdRpm[0], 250.0f), "holds measured speed");
    UtAssert_UINT32_EQ(W.CtrlTimeoutCount, 1);

    ev = DCE_Wheels_Step(&W, T0 + 600u, 0.0f, &act);
    UtAssert_UINT32_EQ(ev & DCE_WEV_CTRL_TIMEOUT, 0); /* reported once */
    UtAssert_UINT32_EQ(W.CtrlTimeoutCount, 1);

    /* A fresh request resumes control and re-arms the timeout */
    DCE_Wheels_ControllerSpeed(&W, 0xF, rpm, T0 + 700u);
    UtAssert_BOOL_FALSE(W.CtrlTimedOut);
    UtAssert_True(Feq(W.TargetRpm[0], 900.0f), "following again");
    ev = DCE_Wheels_Step(&W, T0 + 1201u, 0.0f, &act);
    UtAssert_BITMASK_SET(ev, DCE_WEV_CTRL_TIMEOUT);
    UtAssert_UINT32_EQ(W.CtrlTimeoutCount, 2);
}

static void Test_GroundHasNoTimeout(void)
{
    float        rpm[4] = {300.0f, 300.0f, 300.0f, 300.0f};
    DCE_Action_t act;
    uint32_t     ev;

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    DCE_Wheels_GroundSpeed(&W, 0xF, rpm, 500.0f);
    /* Keep the link alive and wait well past the controller timeout */
    {
        DCE_Proto_Tlm_t t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
        DCE_Wheels_OnTlm(&W, &t, T0 + 900u);
    }
    ev = DCE_Wheels_Step(&W, T0 + 900u, 0.0f, &act);
    UtAssert_UINT32_EQ(ev & DCE_WEV_CTRL_TIMEOUT, 0);
    UtAssert_True(Feq(W.TargetRpm[0], 300.0f), "constant speed is held");
}

/* ---------------------------------------------------------------- idle, faults, safe */

static void Test_Idle(void)
{
    Live(0.0f);
    UtAssert_INT32_EQ(DCE_Wheels_Idle(&W, 0x0), DCE_WCMD_BAD_MASK);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    UtAssert_INT32_EQ(DCE_Wheels_Idle(&W, 0x3), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_IDLE);
    UtAssert_UINT8_EQ(W.Setpt[2], DCE_SETPT_SPEED);
    UtAssert_UINT8_EQ(W.Source, DCE_SOURCE_GROUND);
    UtAssert_INT32_EQ(DCE_Wheels_Idle(&W, 0xC), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Source, DCE_SOURCE_NONE); /* nothing left to command */

    /* IDLE is accepted whoever holds the wheels */
    DCE_Wheels_SetSource(&W, DCE_SOURCE_CONTROLLER, T0);
    UtAssert_INT32_EQ(DCE_Wheels_Idle(&W, 0xF), DCE_WCMD_OK);
}

static void Test_ClearFault(void)
{
    Live(0.0f);
    W.Fault[0] = DCE_FAULT_MOTOR | DCE_FAULT_LINK;
    W.Fault[1] = DCE_FAULT_OVERSPEED;
    UtAssert_INT32_EQ(DCE_Wheels_ClearFault(&W, 0x0), DCE_WCMD_BAD_MASK);
    UtAssert_INT32_EQ(DCE_Wheels_ClearFault(&W, 0x1), DCE_WCMD_OK);
    UtAssert_UINT8_EQ(W.Fault[0], 0);
    UtAssert_UINT8_EQ(W.Fault[1], DCE_FAULT_OVERSPEED);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_IDLE); /* clearing does not restart the wheel */
}

static void Test_Safe(void)
{
    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    DCE_Wheels_SetSafe(&W, true);
    UtAssert_UINT8_EQ(W.Source, DCE_SOURCE_NONE);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_IDLE);
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0), DCE_WCMD_SAFE_INHIBIT);

    /* Repeated Safe reports change nothing; leaving Safe does not restart wheels */
    DCE_Wheels_SetSafe(&W, true);
    DCE_Wheels_SetSafe(&W, false);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_IDLE);
    UtAssert_INT32_EQ(DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0), DCE_WCMD_OK);
}

static void Test_OnTlm_Faults(void)
{
    DCE_Proto_Tlm_t t;
    uint32_t        ev;

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);

    t                   = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    t.meas_speed_rpm[0] = 3500.0f; /* exactly the limit is fine */
    t.meas_speed_rpm[1] = -3500.1f;
    t.meas_speed_rpm[2] = NAN;
    t.motor_fault[3]    = 1;
    ev                  = DCE_Wheels_OnTlm(&W, &t, T0 + 10u);
    UtAssert_BITMASK_SET(ev, DCE_WEV_FAULT_LATCHED);
    UtAssert_UINT8_EQ(W.Fault[0], 0);
    UtAssert_UINT8_EQ(W.Fault[1], DCE_FAULT_OVERSPEED);
    UtAssert_UINT8_EQ(W.Fault[2], DCE_FAULT_OVERSPEED);
    UtAssert_UINT8_EQ(W.Fault[3], DCE_FAULT_MOTOR);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_SPEED);
    UtAssert_UINT8_EQ(W.Setpt[1], DCE_SETPT_IDLE);
    UtAssert_UINT8_EQ(W.Setpt[3], DCE_SETPT_IDLE);
    UtAssert_UINT32_EQ(W.FaultLatchCount, 3);

    /* The same fault again is not a new latch */
    ev = DCE_Wheels_OnTlm(&W, &t, T0 + 20u);
    UtAssert_UINT32_EQ(ev, 0);
    UtAssert_UINT32_EQ(W.FaultLatchCount, 3);
}

static void Test_OnTlm_UnconfiguredWheelIgnored(void)
{
    DCE_Proto_Tlm_t t;

    Cfg.NumWheels = 3;
    DCE_Wheels_Init(&W, &Cfg, 0x0F, 0x0F);
    Live(0.0f);
    t                   = Tlm(DCE_PROTO_OPMODE_IDLE, 0.0f);
    t.meas_speed_rpm[3] = 9999.0f;
    t.motor_fault[3]    = 1;
    UtAssert_UINT32_EQ(DCE_Wheels_OnTlm(&W, &t, T0), 0);
    UtAssert_UINT8_EQ(W.Fault[3], 0);
}

static void Test_OnTlm_LayoutBad(void)
{
    DCE_Proto_Tlm_t t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 9999.0f);

    DCE_Wheels_LinkStart(&W, T0);
    t.layout_ok = false;
    UtAssert_UINT32_EQ(DCE_Wheels_OnTlm(&W, &t, T0 + 10u), DCE_WEV_LAYOUT_BAD);
    UtAssert_BOOL_FALSE(W.HaveTlm);
    UtAssert_UINT32_EQ(W.LastGoodMs, T0); /* not a good reply */
    UtAssert_UINT8_EQ(W.Fault[0], 0);     /* values from an unknown layout are not trusted */
}

static void Test_LinkTimeout(void)
{
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;
    uint32_t        ev;
    unsigned        i;

    /* Not started: no link fault however long it has been */
    ev = DCE_Wheels_Step(&W, T0 + 100000u, 0.0f, &act);
    UtAssert_UINT32_EQ(ev, 0);

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    ev = DCE_Wheels_Step(&W, T0 + 1000u, 0.0f, &act);
    UtAssert_UINT32_EQ(ev & DCE_WEV_FAULT_LATCHED, 0);

    /* A good reply restarts the clock */
    t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    DCE_Wheels_OnTlm(&W, &t, T0 + 900u);
    ev = DCE_Wheels_Step(&W, T0 + 1900u, 0.0f, &act);
    UtAssert_UINT32_EQ(ev & DCE_WEV_FAULT_LATCHED, 0);

    ev = DCE_Wheels_Step(&W, T0 + 1901u, 0.0f, &act);
    UtAssert_BITMASK_SET(ev, DCE_WEV_FAULT_LATCHED);
    for (i = 0; i < DCE_WHEELS_MAX; i++)
    {
        UtAssert_UINT8_EQ(W.Fault[i], DCE_FAULT_LINK);
        UtAssert_UINT8_EQ(W.Setpt[i], DCE_SETPT_IDLE);
    }
    ev = DCE_Wheels_Step(&W, T0 + 1950u, 0.0f, &act);
    UtAssert_UINT32_EQ(ev & DCE_WEV_FAULT_LATCHED, 0); /* latched once */
}

/* ---------------------------------------------------------------- request choice */

static void Test_Action_NeverBlind(void)
{
    DCE_Action_t act;

    DCE_Wheels_LinkStart(&W, T0);
    W.Setpt[0] = DCE_SETPT_SPEED;
    DCE_Wheels_Step(&W, T0, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_NONE);
}

static void Test_Action_IdleIsQuiet(void)
{
    DCE_Action_t act;

    Live(0.0f);
    DCE_Wheels_Step(&W, T0, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_NONE);
}

static void Test_Action_ModeThenSpeed(void)
{
    float           rpm[4] = {100.0f, 200.0f, 300.0f, 400.0f};
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    DCE_Wheels_GroundSpeed(&W, 0xF, rpm, 500.0f);

    DCE_Wheels_Step(&W, T0, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_UINT8_EQ(act.Wheel, 0);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_EXTERNAL);

    /* The DCE has not caught up yet: no repeat until ModeRetryMs, and no speed to idle wheels */
    DCE_Wheels_Step(&W, T0 + 499u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_NONE);
    DCE_Wheels_Step(&W, T0 + 500u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);

    t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    DCE_Wheels_OnTlm(&W, &t, T0 + 550u);
    DCE_Wheels_Step(&W, T0 + 550u, 0.05f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_SPEED);
    UtAssert_UINT8_EQ(act.Wheel, 0);
    UtAssert_True(Feq(act.Value[0], W.CmdRpm[0]) && Feq(act.Value[3], W.CmdRpm[3]), "sends the ramped setpoints");
    UtAssert_True(act.Value[0] > 0.0f && act.Value[0] <= 100.0f, "ramping toward 100 (got %f)",
                  (double)act.Value[0]);
}

static void Test_Action_IdleGoesOutAtOnce(void)
{
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    DCE_Wheels_Step(&W, T0, 0.0f, &act);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_EXTERNAL);

    /* Wheels go external, then the ground idles them 10 ms after the mode command */
    t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    DCE_Wheels_OnTlm(&W, &t, T0 + 5u);
    DCE_Wheels_Idle(&W, 0xF);
    DCE_Wheels_Step(&W, T0 + 10u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_UINT8_EQ(act.Wheel, 0);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_IDLE);
}

static void Test_Action_PerWheelMode(void)
{
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    DCE_Wheels_OnTlm(&W, &t, T0);
    DCE_Wheels_Idle(&W, 0x6); /* wheels 2 and 3 */

    DCE_Wheels_Step(&W, T0, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_UINT8_EQ(act.Wheel, 2);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_IDLE);
    /* The next wheel is not held back by wheel 2's retry timer */
    DCE_Wheels_Step(&W, T0 + 50u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_UINT8_EQ(act.Wheel, 3);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_IDLE);
}

static void Test_Action_UnconfiguredHeldIdle(void)
{
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;

    Cfg.NumWheels = 3;
    DCE_Wheels_Init(&W, &Cfg, 0x0F, 0x0F);
    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);

    /* Wheels 1-3 want EXTERNAL, wheel 4 must stay idle: no all-wheel EXTERNAL */
    DCE_Wheels_Step(&W, T0, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_UINT8_EQ(act.Wheel, 1);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_EXTERNAL);

    /* Wheel 4 found running from an earlier session is idled */
    t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    DCE_Wheels_OnTlm(&W, &t, T0 + 50u);
    DCE_Wheels_Step(&W, T0 + 50u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_UINT8_EQ(act.Wheel, 4);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_IDLE);

    /* With wheel 4 idle, speeds go per wheel, never as an all-wheel command */
    t.op_mode[3] = DCE_PROTO_OPMODE_IDLE;
    DCE_Wheels_OnTlm(&W, &t, T0 + 100u);
    DCE_Wheels_Step(&W, T0 + 100u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_SPEED);
    UtAssert_True(act.Wheel >= 1 && act.Wheel <= 3, "per-wheel speed (wheel %u)", act.Wheel);
}

static void Test_Action_RoundRobinMixed(void)
{
    float           nm[4] = {0.001f, 0.0f, 0.0f, 0.0f};
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;
    uint8_t         seen[5];
    unsigned        k;

    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    DCE_Wheels_GroundTorque(&W, 0x1, nm, 10, T0);
    DCE_Wheels_Idle(&W, 0x4); /* wheel 3 idle */
    t            = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    t.op_mode[2] = DCE_PROTO_OPMODE_IDLE;
    DCE_Wheels_OnTlm(&W, &t, T0);

    memset(seen, 0, sizeof(seen));
    for (k = 0; k < 6; k++)
    {
        DCE_Wheels_Step(&W, T0 + 50u * k, 0.0f, &act);
        UtAssert_True(act.Wheel >= 1 && act.Wheel <= 4, "per-wheel request (wheel %u)", act.Wheel);
        seen[act.Wheel]++;
        if (act.Wheel == 1)
        {
            UtAssert_INT32_EQ(act.Kind, DCE_ACT_TORQUE);
            UtAssert_True(Feq(act.Value[0], 0.001f), "torque value");
        }
        else
        {
            UtAssert_INT32_EQ(act.Kind, DCE_ACT_SPEED);
        }
    }
    UtAssert_UINT8_EQ(seen[1], 2);
    UtAssert_UINT8_EQ(seen[2], 2);
    UtAssert_UINT8_EQ(seen[3], 0); /* the idle wheel is never addressed */
    UtAssert_UINT8_EQ(seen[4], 2);
}

static void Test_Action_UnknownModeRetried(void)
{
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;

    Live(0.0f);
    t = Tlm(DCE_PROTO_OPMODE_UNKNOWN, 0.0f);
    DCE_Wheels_OnTlm(&W, &t, T0);
    DCE_Wheels_Step(&W, T0, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_IDLE);
    DCE_Wheels_Step(&W, T0 + 100u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_NONE);
    DCE_Wheels_Step(&W, T0 + 500u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
}

/* ---------------------------------------------------------------- single-wheel limits */

static void Test_Caps_TorqueUnaddressable(void)
{
    float nm[4] = {0.001f, 0.001f, 0.001f, 0.001f};

    DCE_Wheels_Init(&W, &Cfg, 0x07, 0x07);
    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x8, nm, 5, T0), DCE_WCMD_UNSUPPORTED);
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0xF, nm, 5, T0), DCE_WCMD_UNSUPPORTED);
    UtAssert_UINT8_EQ(W.Setpt[0], DCE_SETPT_SPEED); /* nothing changed */
    UtAssert_INT32_EQ(DCE_Wheels_GroundTorque(&W, 0x7, nm, 5, T0), DCE_WCMD_OK);
}

static void Test_Caps_IdleUnaddressableWheel(void)
{
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;

    DCE_Wheels_Init(&W, &Cfg, 0x07, 0x07);
    Live(0.0f);
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    t = Tlm(DCE_PROTO_OPMODE_EXTERNAL, 0.0f);
    DCE_Wheels_OnTlm(&W, &t, T0);

    /* Wheel 4 cannot be idled alone: every wheel is idled */
    DCE_Wheels_Idle(&W, 0x8);
    DCE_Wheels_Step(&W, T0 + 10u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_UINT8_EQ(act.Wheel, 0);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_IDLE);

    /* Then wheels 1-3 are switched back one by one, without waiting for the retry time */
    t = Tlm(DCE_PROTO_OPMODE_IDLE, 0.0f);
    DCE_Wheels_OnTlm(&W, &t, T0 + 20u);
    DCE_Wheels_Step(&W, T0 + 20u, 0.0f, &act);
    UtAssert_INT32_EQ(act.Kind, DCE_ACT_MODE);
    UtAssert_UINT8_EQ(act.Wheel, 1);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_EXTERNAL);
    DCE_Wheels_Step(&W, T0 + 70u, 0.0f, &act);
    UtAssert_UINT8_EQ(act.Wheel, 2);
    DCE_Wheels_Step(&W, T0 + 120u, 0.0f, &act);
    UtAssert_UINT8_EQ(act.Wheel, 3);
    UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_EXTERNAL);
}

static void Test_Caps_ExternalBlocked(void)
{
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;
    uint32_t        ev;
    unsigned        k;
    unsigned        blocked_events = 0;

    DCE_Wheels_Init(&W, &Cfg, 0x07, 0x07);
    Live(0.0f);
    W.Fault[1] = DCE_FAULT_MOTOR; /* wheel 2 must stay idle */
    DCE_Wheels_SetSource(&W, DCE_SOURCE_GROUND, T0);
    UtAssert_UINT8_EQ(W.Setpt[3], DCE_SETPT_SPEED);

    t = Tlm(DCE_PROTO_OPMODE_IDLE, 0.0f);
    for (k = 0; k < 20; k++)
    {
        DCE_Wheels_OnTlm(&W, &t, T0 + 50u * k);
        ev = DCE_Wheels_Step(&W, T0 + 50u * k, 0.0f, &act);
        if ((ev & DCE_WEV_MODE_BLOCKED) != 0u)
        {
            blocked_events++;
        }
        if (act.Kind == DCE_ACT_MODE)
        {
            UtAssert_True(act.Wheel == 1 || act.Wheel == 3, "EXTERNAL only to wheels 1 and 3 (got %u)", act.Wheel);
            UtAssert_INT32_EQ(act.Mode, DCE_PROTO_WHEEL_EXTERNAL);
        }
    }
    UtAssert_UINT32_EQ(blocked_events, 1); /* reported once */
    UtAssert_BOOL_TRUE(W.ModeBlocked[3]);

    /* Once wheel 4 no longer wants EXTERNAL the block clears */
    DCE_Wheels_Idle(&W, 0x8);
    DCE_Wheels_Step(&W, T0 + 2000u, 0.0f, &act);
    UtAssert_BOOL_FALSE(W.ModeBlocked[3]);
}

/* ---------------------------------------------------------------- invariants */

static uint32_t Rng = 12345u;

static uint32_t Rand(void)
{
    Rng = Rng * 1664525u + 1013904223u;
    return Rng >> 8;
}

static float RandF(float lo, float hi)
{
    return lo + (hi - lo) * (float)(Rand() % 10001u) / 10000.0f;
}

/* EXTERNAL may only reach configured wheels that have a setpoint, and never in Safe. */
static bool ExternalAllowed(const DCE_Action_t *act)
{
    unsigned i;

    if (W.SafeInhibit)
    {
        return false;
    }
    if (act->Wheel != 0u)
    {
        return act->Wheel <= W.Cfg.NumWheels && W.Setpt[act->Wheel - 1u] != DCE_SETPT_IDLE;
    }
    if (W.Cfg.NumWheels != DCE_WHEELS_MAX)
    {
        return false;
    }
    for (i = 0; i < DCE_WHEELS_MAX; i++)
    {
        if (W.Setpt[i] == DCE_SETPT_IDLE)
        {
            return false;
        }
    }
    return true;
}

/*
** Random commands, telemetry and time steps. After every step:
**  - a speed request never exceeds MaxRpm and a torque request never exceeds MaxTestTorqueNm
**  - no speed or torque request reaches a wheel that is idle or latched faulted
**  - an all-wheel request is a speed request only when every wheel holds speed
**  - wheels outside NumWheels are never commanded anything but IDLE
**  - in Safe, nothing but IDLE goes out
*/
static void Test_Invariants(void)
{
    DCE_Action_t    act;
    DCE_Proto_Tlm_t t;
    uint32_t        now = T0;
    unsigned        trial;
    unsigned        step;
    unsigned        i;
    unsigned        violations = 0;
    unsigned        actions    = 0;
    float           v[4];

    for (trial = 0; trial < 200; trial++)
    {
        Setup();
        Cfg.NumWheels = (uint8_t)(1u + Rand() % 4u);
        if (Rand() % 2u == 0u)
        {
            DCE_Wheels_Init(&W, &Cfg, 0x0F, 0x0F);
        }
        else
        {
            DCE_Wheels_Init(&W, &Cfg, 0x07, 0x07); /* wheel 4 not addressable alone */
        }
        DCE_Wheels_LinkStart(&W, now);

        for (step = 0; step < 300; step++)
        {
            uint8_t mask = (uint8_t)(Rand() % 16u);

            for (i = 0; i < 4; i++)
            {
                v[i] = RandF(-4000.0f, 4000.0f);
            }
            switch (Rand() % 12u)
            {
                case 0:
                    DCE_Wheels_SetSource(&W, (uint8_t)(Rand() % 3u), now);
                    break;
                case 1:
                    DCE_Wheels_GroundSpeed(&W, mask, v, RandF(1.0f, 600.0f));
                    break;
                case 2:
                    for (i = 0; i < 4; i++)
                    {
                        v[i] = RandF(-0.006f, 0.006f);
                    }
                    DCE_Wheels_GroundTorque(&W, mask, v, (uint16_t)(Rand() % 4u), now);
                    break;
                case 3:
                case 4:
                    DCE_Wheels_ControllerSpeed(&W, mask, v, now);
                    break;
                case 5:
                    DCE_Wheels_Idle(&W, mask);
                    break;
                case 6:
                    DCE_Wheels_ClearFault(&W, mask);
                    break;
                case 7:
                    DCE_Wheels_SetSafe(&W, (Rand() % 4u) == 0u);
                    break;
                default:
                    break;
            }

            if (Rand() % 8u != 0u) /* sometimes the reply is lost */
            {
                memset(&t, 0, sizeof(t));
                t.layout_ok = (Rand() % 50u) != 0u;
                for (i = 0; i < 4; i++)
                {
                    t.op_mode[i]        = (DCE_Proto_OpMode_t)(Rand() % 3u);
                    t.meas_speed_rpm[i] = RandF(-3600.0f, 3600.0f);
                    t.motor_fault[i]    = (uint8_t)((Rand() % 100u) == 0u);
                }
                DCE_Wheels_OnTlm(&W, &t, now);
            }

            now += 1u + Rand() % 120u;
            DCE_Wheels_Step(&W, now, 0.05f, &act);
            if (act.Kind == DCE_ACT_NONE)
            {
                continue;
            }
            actions++;

            if (act.Kind == DCE_ACT_MODE)
            {
                if (act.Wheel != 0u && (W.ModeSel & (1u << (act.Wheel - 1u))) == 0u)
                {
                    violations++;
                    UtAssert_Failed("mode to unaddressable wheel %u (trial %u)", act.Wheel, trial);
                }
                if (act.Mode == DCE_PROTO_WHEEL_EXTERNAL && !ExternalAllowed(&act))
                {
                    violations++;
                    UtAssert_Failed("EXTERNAL to wheel %u (trial %u step %u)", act.Wheel, trial, step);
                }
                continue;
            }
            if (W.SafeInhibit)
            {
                violations++;
                UtAssert_Failed("request kind %d in Safe (trial %u step %u)", (int)act.Kind, trial, step);
            }
            if (act.Wheel == 0u)
            {
                if (act.Kind != DCE_ACT_SPEED || W.Cfg.NumWheels != 4u)
                {
                    violations++;
                    UtAssert_Failed("bad all-wheel request (trial %u step %u)", trial, step);
                }
                for (i = 0; i < 4; i++)
                {
                    if (W.Setpt[i] != DCE_SETPT_SPEED || W.Fault[i] != 0u || !(fabsf(act.Value[i]) <= W.Cfg.MaxRpm))
                    {
                        violations++;
                        UtAssert_Failed("all-wheel speed reaches wheel %u in setpt %u fault %u value %f (trial %u)",
                                        i + 1, W.Setpt[i], W.Fault[i], (double)act.Value[i], trial);
                    }
                }
            }
            else
            {
                unsigned k = act.Wheel - 1u;

                if (act.Wheel > W.Cfg.NumWheels || W.Setpt[k] == DCE_SETPT_IDLE || W.Fault[k] != 0u)
                {
                    violations++;
                    UtAssert_Failed("request to idle, faulted or unconfigured wheel %u (trial %u)", act.Wheel, trial);
                }
                if (act.Kind == DCE_ACT_SPEED && !(fabsf(act.Value[k]) <= W.Cfg.MaxRpm))
                {
                    violations++;
                    UtAssert_Failed("speed %f beyond limit", (double)act.Value[k]);
                }
                if (act.Kind == DCE_ACT_TORQUE && (W.TorqueSel & (1u << k)) == 0u)
                {
                    violations++;
                    UtAssert_Failed("torque to unaddressable wheel %u (trial %u)", act.Wheel, trial);
                }
                if (act.Kind == DCE_ACT_TORQUE && !(fabsf(act.Value[k]) <= W.Cfg.MaxTestTorqueNm))
                {
                    violations++;
                    UtAssert_Failed("torque %f beyond limit", (double)act.Value[k]);
                }
            }
        }
    }
    UtAssert_UINT32_EQ(violations, 0);
    /* Guard against a generator that never produces requests */
    UtAssert_True(actions > 5000u, "%u requests checked", actions);
}

void UtTest_Setup(void)
{
#define ADD(test) UtTest_Add(test, Setup, Teardown, #test)
    ADD(Test_ValidateConfig);
    ADD(Test_Init);
    ADD(Test_Init_UnvalidatedWheelCount);
    ADD(Test_SetSource);
    ADD(Test_SetSource_NoTlmHoldsZero);
    ADD(Test_SetSource_ClampsMeasured);
    ADD(Test_SetSource_FaultsAndSafe);
    ADD(Test_GroundSpeed_Checks);
    ADD(Test_GroundSpeed_ThreeWheels);
    ADD(Test_GroundSpeed_Faulted);
    ADD(Test_GroundSpeed_RevivesIdledWheel);
    ADD(Test_Ramp);
    ADD(Test_GroundTorque);
    ADD(Test_GroundTorque_ClockWrap);
    ADD(Test_ControllerSpeed);
    ADD(Test_ControllerCannotReviveIdle);
    ADD(Test_ControllerTimeout);
    ADD(Test_GroundHasNoTimeout);
    ADD(Test_Idle);
    ADD(Test_ClearFault);
    ADD(Test_Safe);
    ADD(Test_OnTlm_Faults);
    ADD(Test_OnTlm_UnconfiguredWheelIgnored);
    ADD(Test_OnTlm_LayoutBad);
    ADD(Test_LinkTimeout);
    ADD(Test_Action_NeverBlind);
    ADD(Test_Action_IdleIsQuiet);
    ADD(Test_Action_ModeThenSpeed);
    ADD(Test_Action_IdleGoesOutAtOnce);
    ADD(Test_Action_PerWheelMode);
    ADD(Test_Action_UnconfiguredHeldIdle);
    ADD(Test_Action_RoundRobinMixed);
    ADD(Test_Action_UnknownModeRetried);
    ADD(Test_Caps_TorqueUnaddressable);
    ADD(Test_Caps_IdleUnaddressableWheel);
    ADD(Test_Caps_ExternalBlocked);
    ADD(Test_Invariants);
#undef ADD
}
