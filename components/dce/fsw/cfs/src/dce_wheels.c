/*******************************************************************************
** File: dce_wheels.c
**
** Purpose:
**   Wheel command logic for the DCE app. See dce_wheels.h.
**
**   Safety rules implemented here (docs/DCE_APP_DESIGN.md, "Safety rules"):
**   - Only one source commands the wheels; IDLE is accepted from anyone.
**   - Automation (the CONTROLLER source) can only request speeds. Torque is
**     a time-limited ground test: the app never counts on the DCE to stop a
**     torque command by itself.
**   - A silent controller makes the wheels hold their measured speed.
**   - Overspeed, a DCE motor fault or a dead link latch the wheel idle until
**     the ground clears it.
**
*******************************************************************************/
#include <float.h>
#include <string.h>

#include "dce_wheels.h"

#define DCE_MAX_POLL_HZ        50u
#define DCE_MAX_RAMP_RPM_S     20000.0f
#define DCE_MAX_TORQUE_TEST_S  60u

/*
** Configured wheel count, never above the array size. ValidateConfig already
** enforces this; the clamp keeps every loop in bounds even for a config that
** skipped validation, and lets the compiler prove it.
*/
static unsigned nwheels(const DCE_Wheels_t *w)
{
    return (w->Cfg.NumWheels <= DCE_WHEELS_MAX) ? w->Cfg.NumWheels : DCE_WHEELS_MAX;
}

static bool mask_valid(const DCE_Wheels_t *w, uint8_t mask)
{
    uint8_t all = (uint8_t)((1u << nwheels(w)) - 1u);

    return mask != 0u && (mask & (uint8_t)~all) == 0u;
}

static bool elapsed_at_least(uint32_t now_ms, uint32_t then_ms, uint32_t span_ms)
{
    return (uint32_t)(now_ms - then_ms) >= span_ms;
}

static bool finite_abs_le(float x, float limit)
{
    return x >= -limit && x <= limit; /* False for NaN */
}

static bool is_finite(float x)
{
    return x >= -FLT_MAX && x <= FLT_MAX; /* False for NaN and infinities */
}

static float clampf(float x, float limit)
{
    if (x > limit)
    {
        return limit;
    }
    if (x < -limit)
    {
        return -limit;
    }
    return x;
}

/* Speed to start a new speed setpoint from, so nothing jumps. */
static float start_rpm(const DCE_Wheels_t *w, unsigned i)
{
    if (w->HaveTlm)
    {
        return clampf(w->Tlm.meas_speed_rpm[i], w->Cfg.MaxRpm);
    }
    return 0.0f;
}

static void hold_measured(DCE_Wheels_t *w, unsigned i)
{
    w->Setpt[i]     = DCE_SETPT_SPEED;
    w->CmdRpm[i]    = start_rpm(w, i);
    w->TargetRpm[i] = w->CmdRpm[i];
    w->TorqueNm[i]  = 0.0f;
}

static void set_idle(DCE_Wheels_t *w, unsigned i)
{
    w->Setpt[i]     = DCE_SETPT_IDLE;
    w->CmdRpm[i]    = 0.0f;
    w->TargetRpm[i] = 0.0f;
    w->TorqueNm[i]  = 0.0f;
}

static bool any_active(const DCE_Wheels_t *w)
{
    unsigned i;

    for (i = 0; i < nwheels(w); i++)
    {
        if (w->Setpt[i] != DCE_SETPT_IDLE)
        {
            return true;
        }
    }
    return false;
}

static uint32_t latch(DCE_Wheels_t *w, unsigned i, uint8_t reason)
{
    if ((w->Fault[i] & reason) != 0u)
    {
        return 0u;
    }
    w->Fault[i] |= reason;
    w->FaultLatchCount++;
    set_idle(w, i);
    return DCE_WEV_FAULT_LATCHED;
}

int32_t DCE_Wheels_ValidateConfig(const DCE_Config_t *cfg, float proto_max_rpm, float proto_max_torque)
{
    if (cfg == NULL)
    {
        return 1;
    }
    if (cfg->Generation != 3u && cfg->Generation != 4u)
    {
        return 1;
    }
    if (cfg->NumWheels < 1u || cfg->NumWheels > DCE_WHEELS_MAX)
    {
        return 2;
    }
    if (cfg->PollHz < 1u || cfg->PollHz > DCE_MAX_POLL_HZ)
    {
        return 3;
    }
    if (cfg->CtrlTimeoutMs < 50u || cfg->CtrlTimeoutMs > 10000u)
    {
        return 4;
    }
    if (cfg->LinkTimeoutMs < 100u || cfg->LinkTimeoutMs > 10000u)
    {
        return 5;
    }
    if (cfg->ReplyTimeoutMs < 5u || cfg->ReplyTimeoutMs > 500u)
    {
        return 6;
    }
    if (cfg->ModeRetryMs < 50u || cfg->ModeRetryMs > 5000u)
    {
        return 7;
    }
    if (cfg->MaxTorqueTestSec < 1u || cfg->MaxTorqueTestSec > DCE_MAX_TORQUE_TEST_S)
    {
        return 8;
    }
    /* Field 9 is Spare */
    if (!(cfg->MaxRpm > 0.0f) || (proto_max_rpm > 0.0f && cfg->MaxRpm > proto_max_rpm))
    {
        return 10;
    }
    if (!(cfg->MaxRampRpmPerSec > 0.0f && cfg->MaxRampRpmPerSec <= DCE_MAX_RAMP_RPM_S))
    {
        return 11;
    }
    if (!(cfg->OverspeedRpm > cfg->MaxRpm) || (proto_max_rpm > 0.0f && cfg->OverspeedRpm > proto_max_rpm))
    {
        return 12;
    }
    if (!(cfg->MaxTestTorqueNm >= 0.0f) || (proto_max_torque > 0.0f && cfg->MaxTestTorqueNm > proto_max_torque))
    {
        return 13;
    }
    return 0;
}

void DCE_Wheels_Init(DCE_Wheels_t *w, const DCE_Config_t *cfg, uint8_t mode_sel, uint8_t torque_sel)
{
    memset(w, 0, sizeof(*w));
    w->Cfg       = *cfg;
    w->ModeSel   = mode_sel;
    w->TorqueSel = torque_sel;
    w->Source    = DCE_SOURCE_NONE;
}

void DCE_Wheels_LinkStart(DCE_Wheels_t *w, uint32_t now_ms)
{
    w->LinkStarted = true;
    w->HaveTlm     = false;
    w->LastGoodMs  = now_ms;
    memset(w->ModeSent, 0, sizeof(w->ModeSent));
}

int32_t DCE_Wheels_SetSource(DCE_Wheels_t *w, uint8_t source, uint32_t now_ms)
{
    unsigned i;
    bool     any_usable = false;

    if (source != DCE_SOURCE_NONE && source != DCE_SOURCE_GROUND && source != DCE_SOURCE_CONTROLLER)
    {
        return DCE_WCMD_BAD_SOURCE;
    }
    if (source == DCE_SOURCE_NONE)
    {
        for (i = 0; i < DCE_WHEELS_MAX; i++)
        {
            set_idle(w, i);
        }
        w->Source = DCE_SOURCE_NONE;
        return DCE_WCMD_OK;
    }
    if (w->SafeInhibit)
    {
        return DCE_WCMD_SAFE_INHIBIT;
    }
    for (i = 0; i < nwheels(w); i++)
    {
        if (w->Fault[i] == 0u)
        {
            any_usable = true;
        }
    }
    if (!any_usable)
    {
        return DCE_WCMD_FAULTED;
    }

    w->Source = source;
    for (i = 0; i < nwheels(w); i++)
    {
        if (w->Fault[i] == 0u)
        {
            hold_measured(w, i);
            w->RampRpmPerSec[i] = w->Cfg.MaxRampRpmPerSec;
        }
        else
        {
            set_idle(w, i);
        }
    }
    w->LastCtrlMs   = now_ms;
    w->CtrlTimedOut = false;
    return DCE_WCMD_OK;
}

int32_t DCE_Wheels_GroundSpeed(DCE_Wheels_t *w, uint8_t mask, const float rpm[DCE_WHEELS_MAX], float ramp_rpm_s)
{
    unsigned i;
    bool     applied = false;

    if (w->Source != DCE_SOURCE_GROUND)
    {
        return DCE_WCMD_WRONG_SOURCE;
    }
    if (!mask_valid(w, mask))
    {
        return DCE_WCMD_BAD_MASK;
    }
    if (!(ramp_rpm_s > 0.0f && ramp_rpm_s <= w->Cfg.MaxRampRpmPerSec))
    {
        return DCE_WCMD_OUT_OF_RANGE;
    }
    for (i = 0; i < nwheels(w); i++)
    {
        if ((mask & (1u << i)) != 0u && !finite_abs_le(rpm[i], w->Cfg.MaxRpm))
        {
            return DCE_WCMD_OUT_OF_RANGE;
        }
    }
    for (i = 0; i < nwheels(w); i++)
    {
        if ((mask & (1u << i)) == 0u || w->Fault[i] != 0u)
        {
            continue;
        }
        if (w->Setpt[i] != DCE_SETPT_SPEED)
        {
            hold_measured(w, i);
        }
        w->TargetRpm[i]     = rpm[i];
        w->RampRpmPerSec[i] = ramp_rpm_s;
        applied             = true;
    }
    return applied ? DCE_WCMD_OK : DCE_WCMD_FAULTED;
}

int32_t DCE_Wheels_GroundTorque(DCE_Wheels_t *w, uint8_t mask, const float torque_nm[DCE_WHEELS_MAX],
                                uint16_t duration_s, uint32_t now_ms)
{
    unsigned i;
    bool     applied = false;

    if (w->Source != DCE_SOURCE_GROUND)
    {
        return DCE_WCMD_WRONG_SOURCE;
    }
    if (!mask_valid(w, mask))
    {
        return DCE_WCMD_BAD_MASK;
    }
    if ((mask & (uint8_t)~w->TorqueSel) != 0u)
    {
        return DCE_WCMD_UNSUPPORTED; /* The DCE cannot torque that wheel on its own */
    }
    if (duration_s < 1u || duration_s > w->Cfg.MaxTorqueTestSec)
    {
        return DCE_WCMD_OUT_OF_RANGE;
    }
    for (i = 0; i < nwheels(w); i++)
    {
        if ((mask & (1u << i)) != 0u && !finite_abs_le(torque_nm[i], w->Cfg.MaxTestTorqueNm))
        {
            return DCE_WCMD_OUT_OF_RANGE;
        }
    }
    for (i = 0; i < nwheels(w); i++)
    {
        if ((mask & (1u << i)) == 0u || w->Fault[i] != 0u)
        {
            continue;
        }
        w->Setpt[i]       = DCE_SETPT_TORQUE;
        w->TorqueNm[i]    = torque_nm[i];
        w->TorqueEndMs[i] = now_ms + (uint32_t)duration_s * 1000u;
        applied           = true;
    }
    return applied ? DCE_WCMD_OK : DCE_WCMD_FAULTED;
}

int32_t DCE_Wheels_ControllerSpeed(DCE_Wheels_t *w, uint8_t mask, const float rpm[DCE_WHEELS_MAX], uint32_t now_ms)
{
    unsigned i;

    if (w->Source != DCE_SOURCE_CONTROLLER)
    {
        return DCE_WCMD_WRONG_SOURCE;
    }
    if (!mask_valid(w, mask))
    {
        return DCE_WCMD_BAD_MASK;
    }
    for (i = 0; i < nwheels(w); i++)
    {
        if ((mask & (1u << i)) != 0u && !is_finite(rpm[i]))
        {
            return DCE_WCMD_OUT_OF_RANGE;
        }
    }
    /* Only wheels already holding speed follow the controller; an idled wheel stays idle. */
    for (i = 0; i < nwheels(w); i++)
    {
        if ((mask & (1u << i)) == 0u || w->Setpt[i] != DCE_SETPT_SPEED)
        {
            continue;
        }
        if (!finite_abs_le(rpm[i], w->Cfg.MaxRpm))
        {
            w->CtrlSaturationCount++;
        }
        w->TargetRpm[i]     = clampf(rpm[i], w->Cfg.MaxRpm);
        w->RampRpmPerSec[i] = w->Cfg.MaxRampRpmPerSec;
    }
    w->LastCtrlMs   = now_ms;
    w->CtrlTimedOut = false;
    return DCE_WCMD_OK;
}

int32_t DCE_Wheels_Idle(DCE_Wheels_t *w, uint8_t mask)
{
    unsigned i;

    if (!mask_valid(w, mask))
    {
        return DCE_WCMD_BAD_MASK;
    }
    for (i = 0; i < nwheels(w); i++)
    {
        if ((mask & (1u << i)) != 0u)
        {
            set_idle(w, i);
        }
    }
    if (!any_active(w))
    {
        w->Source = DCE_SOURCE_NONE;
    }
    return DCE_WCMD_OK;
}

int32_t DCE_Wheels_ClearFault(DCE_Wheels_t *w, uint8_t mask)
{
    unsigned i;

    if (!mask_valid(w, mask))
    {
        return DCE_WCMD_BAD_MASK;
    }
    for (i = 0; i < nwheels(w); i++)
    {
        if ((mask & (1u << i)) != 0u)
        {
            w->Fault[i] = 0u; /* The wheel stays idle until commanded again */
        }
    }
    /* A link fault cleared while the link is still dead latches again on the next cycle. */
    return DCE_WCMD_OK;
}

void DCE_Wheels_SetSafe(DCE_Wheels_t *w, bool safe)
{
    unsigned i;

    if (safe && !w->SafeInhibit)
    {
        for (i = 0; i < DCE_WHEELS_MAX; i++)
        {
            set_idle(w, i);
        }
        w->Source = DCE_SOURCE_NONE;
    }
    w->SafeInhibit = safe;
}

uint32_t DCE_Wheels_OnTlm(DCE_Wheels_t *w, const DCE_Proto_Tlm_t *tlm, uint32_t now_ms)
{
    uint32_t events = 0u;
    unsigned i;

    if (!tlm->layout_ok)
    {
        /* Values decoded from an unknown layout are meaningless; treat as no reply. */
        return DCE_WEV_LAYOUT_BAD;
    }
    w->Tlm        = *tlm;
    w->HaveTlm    = true;
    w->LastGoodMs = now_ms;
    for (i = 0; i < nwheels(w); i++)
    {
        if (!finite_abs_le(tlm->meas_speed_rpm[i], w->Cfg.OverspeedRpm))
        {
            events |= latch(w, i, DCE_FAULT_OVERSPEED);
        }
        if (tlm->motor_fault[i] != 0u)
        {
            events |= latch(w, i, DCE_FAULT_MOTOR);
        }
    }
    return events;
}

static uint8_t sent_code(bool ext)
{
    return ext ? DCE_MODE_SENT_EXTERNAL : DCE_MODE_SENT_IDLE;
}

static void note_mode_sent(DCE_Wheels_t *w, unsigned i, bool ext, uint32_t now_ms)
{
    w->ModeSent[i]   = sent_code(ext);
    w->LastModeMs[i] = now_ms;
}

/* Returns DCE_WEV_MODE_BLOCKED when a wheel newly cannot be switched to EXTERNAL. */
static uint32_t choose_action(DCE_Wheels_t *w, uint32_t now_ms, DCE_Action_t *act)
{
    unsigned i;
    bool     want_ext[DCE_WHEELS_MAX];
    bool     due[DCE_WHEELS_MAX];
    bool     uniform = true;
    bool     any_due = false;
    bool     all_speed;
    uint32_t events = 0u;
    unsigned n      = nwheels(w);

    memset(act, 0, sizeof(*act));
    act->Kind = DCE_ACT_NONE;
    if (!w->HaveTlm)
    {
        return 0u; /* Never command blind */
    }

    /* Wheels the table leaves unconfigured are held idle too. */
    for (i = 0; i < DCE_WHEELS_MAX; i++)
    {
        bool is_ext   = (w->Tlm.op_mode[i] == DCE_PROTO_OPMODE_EXTERNAL);
        bool is_idle  = (w->Tlm.op_mode[i] == DCE_PROTO_OPMODE_IDLE);
        bool mismatch;

        want_ext[i] = (i < n) && (w->Setpt[i] != DCE_SETPT_IDLE);
        if (want_ext[i] != want_ext[0])
        {
            uniform = false;
        }
        mismatch = (want_ext[i] && !is_ext) || (!want_ext[i] && !is_idle);
        /* A changed mode goes out at once; the same mode is repeated only after ModeRetryMs. */
        due[i] = mismatch && (w->ModeSent[i] != sent_code(want_ext[i]) ||
                              elapsed_at_least(now_ms, w->LastModeMs[i], w->Cfg.ModeRetryMs));
        any_due = any_due || due[i];
        if (!mismatch || !want_ext[i])
        {
            w->ModeBlocked[i] = false;
        }
    }

    /* Mode changes come first: speed and torque need EXTERNAL. */
    if (any_due && uniform)
    {
        act->Kind  = DCE_ACT_MODE;
        act->Wheel = 0u;
        act->Mode  = want_ext[0] ? DCE_PROTO_WHEEL_EXTERNAL : DCE_PROTO_WHEEL_IDLE;
        for (i = 0; i < DCE_WHEELS_MAX; i++)
        {
            note_mode_sent(w, i, want_ext[0], now_ms);
        }
        return 0u;
    }
    for (i = 0; i < DCE_WHEELS_MAX && any_due; i++)
    {
        if (!due[i])
        {
            continue;
        }
        act->Kind = DCE_ACT_MODE;
        act->Mode = want_ext[i] ? DCE_PROTO_WHEEL_EXTERNAL : DCE_PROTO_WHEEL_IDLE;
        if ((w->ModeSel & (1u << i)) != 0u)
        {
            act->Wheel = (uint8_t)(i + 1u);
            note_mode_sent(w, i, want_ext[i], now_ms);
            return events;
        }
        if (!want_ext[i])
        {
            /* Idle every wheel: always safe, and the others are switched back one by one. */
            unsigned k;

            act->Wheel = 0u;
            for (k = 0; k < DCE_WHEELS_MAX; k++)
            {
                note_mode_sent(w, k, false, now_ms);
            }
            return events;
        }
        /* EXTERNAL for this wheel alone is impossible, and for all wheels would wake idle ones. */
        act->Kind = DCE_ACT_NONE;
        if (!w->ModeBlocked[i])
        {
            w->ModeBlocked[i] = true;
            events |= DCE_WEV_MODE_BLOCKED;
        }
    }

    all_speed = (n == DCE_WHEELS_MAX);
    for (i = 0; i < n; i++)
    {
        if (w->Setpt[i] != DCE_SETPT_SPEED || w->Tlm.op_mode[i] != DCE_PROTO_OPMODE_EXTERNAL)
        {
            all_speed = false;
        }
    }
    if (all_speed)
    {
        /* Every wheel holds speed: one all-wheel command, re-sent each cycle. */
        act->Kind  = DCE_ACT_SPEED;
        act->Wheel = 0u;
        for (i = 0; i < n; i++)
        {
            act->Value[i] = w->CmdRpm[i];
        }
        return events;
    }

    /* Otherwise an all-wheel command would also reach idle wheels or switch a
    ** torque wheel's control mode, so address one active wheel per cycle in turn. */
    for (i = 0; i < n; i++)
    {
        unsigned k = (w->RoundRobin + i) % n;

        if (w->Tlm.op_mode[k] != DCE_PROTO_OPMODE_EXTERNAL || w->Setpt[k] == DCE_SETPT_IDLE)
        {
            continue;
        }
        act->Wheel = (uint8_t)(k + 1u);
        if (w->Setpt[k] == DCE_SETPT_TORQUE)
        {
            act->Kind     = DCE_ACT_TORQUE;
            act->Value[k] = w->TorqueNm[k];
        }
        else
        {
            act->Kind     = DCE_ACT_SPEED;
            act->Value[k] = w->CmdRpm[k];
        }
        w->RoundRobin = (uint8_t)((k + 1u) % n);
        return events;
    }
    return events;
}

uint32_t DCE_Wheels_Step(DCE_Wheels_t *w, uint32_t now_ms, float dt_s, DCE_Action_t *act)
{
    uint32_t events = 0u;
    unsigned i;

    /* Dead link: latch every configured wheel idle. */
    if (w->LinkStarted && elapsed_at_least(now_ms, w->LastGoodMs, (uint32_t)w->Cfg.LinkTimeoutMs + 1u))
    {
        for (i = 0; i < nwheels(w); i++)
        {
            events |= latch(w, i, DCE_FAULT_LINK);
        }
    }

    /* Silent controller: hold measured speeds once. */
    if (w->Source == DCE_SOURCE_CONTROLLER && !w->CtrlTimedOut &&
        elapsed_at_least(now_ms, w->LastCtrlMs, (uint32_t)w->Cfg.CtrlTimeoutMs + 1u))
    {
        for (i = 0; i < nwheels(w); i++)
        {
            if (w->Setpt[i] == DCE_SETPT_SPEED)
            {
                hold_measured(w, i);
            }
        }
        w->CtrlTimedOut = true;
        w->CtrlTimeoutCount++;
        events |= DCE_WEV_CTRL_TIMEOUT;
    }

    for (i = 0; i < nwheels(w); i++)
    {
        /* Torque test over: hold the speed it reached. */
        if (w->Setpt[i] == DCE_SETPT_TORQUE && (int32_t)(now_ms - w->TorqueEndMs[i]) >= 0)
        {
            hold_measured(w, i);
            events |= DCE_WEV_TORQUE_TEST_END;
        }

        if (w->Setpt[i] == DCE_SETPT_SPEED && dt_s > 0.0f)
        {
            float step = w->RampRpmPerSec[i] * dt_s;
            float err  = w->TargetRpm[i] - w->CmdRpm[i];

            if (err > step)
            {
                w->CmdRpm[i] += step;
            }
            else if (err < -step)
            {
                w->CmdRpm[i] -= step;
            }
            else
            {
                w->CmdRpm[i] = w->TargetRpm[i];
            }
            w->CmdRpm[i] = clampf(w->CmdRpm[i], w->Cfg.MaxRpm);
        }
    }

    events |= choose_action(w, now_ms, act);
    return events;
}
