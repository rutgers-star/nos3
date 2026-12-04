#include "mgr_app.h"

#if MGR_CFG_NOS3_MODE_OUTPUTS
#include "generic_adcs_msg.h"
#include "generic_adcs_adac.h"
#include "generic_adcs_msgids.h"
#include "generic_eps_msg.h"
#include "generic_eps_msgids.h"
#include "generic_imu_msg.h"
#include "generic_imu_msgids.h"
#include "generic_mag_msg.h"
#include "generic_mag_msgids.h"
#include "generic_reaction_wheel_msg.h"
#include "generic_reaction_wheel_msgids.h"
#include "generic_star_tracker_msg.h"
#include "generic_star_tracker_msgids.h"
#include "generic_torquer_msg.h"
#include "generic_torquer_msgids.h"
#include "thermal_control_msg.h"
#include "thermal_control_msgids.h"

/* cfg/sims/nos3-simulator.xml maps EPS switch 1 to the simulated star tracker. */
#define MGR_NOS3_TRACKER_SWITCH 1
#define MGR_NOS3_WHEEL_COUNT    3
#define MGR_NOS3_EPS_SWITCH_OFF 0x00
#define MGR_NOS3_EPS_SWITCH_ON  0xAA

static bool MGR_FinishModeCommand(CFE_MSG_Message_t *msg, CFE_MSG_FcnCode_t code)
{
    return CFE_MSG_SetFcnCode(msg, code) == CFE_SUCCESS &&
           CFE_MSG_GenerateChecksum(msg) == CFE_SUCCESS &&
           CFE_SB_TransmitMsg(msg, true) == CFE_SUCCESS;
}

static bool MGR_SendToggle(CFE_SB_MsgId_Atom_t mid, CFE_MSG_FcnCode_t code)
{
    MGR_NoArgs_cmd_t   cmd;
    CFE_MSG_Message_t *msg = CFE_MSG_PTR(cmd.CmdHeader);

    return CFE_MSG_Init(msg, CFE_SB_ValueToMsgId(mid), sizeof(cmd)) == CFE_SUCCESS &&
           MGR_FinishModeCommand(msg, code);
}

static bool MGR_SendWheelMode(uint8 wheel, bool enabled)
{
    GENERIC_RW_Cmd_t    cmd;
    CFE_MSG_Message_t *msg = CFE_MSG_PTR(cmd.CmdHeader);

    if (CFE_MSG_Init(msg, CFE_SB_ValueToMsgId(GENERIC_RW_APP_CMD_MID), sizeof(cmd)) != CFE_SUCCESS)
    {
        return false;
    }
    cmd.wheel_number = wheel;
    return MGR_FinishModeCommand(msg, enabled ? GENERIC_RW_ENABLE_CC : GENERIC_RW_DISABLE_CC);
}

static bool MGR_SendTrackerPower(bool enabled)
{
    GENERIC_EPS_Switch_cmd_t cmd;
    CFE_MSG_Message_t      *msg = CFE_MSG_PTR(cmd.CmdHeader);

    if (CFE_MSG_Init(msg, CFE_SB_ValueToMsgId(GENERIC_EPS_CMD_MID), sizeof(cmd)) != CFE_SUCCESS)
    {
        return false;
    }
    cmd.SwitchNumber = MGR_NOS3_TRACKER_SWITCH;
    cmd.State        = enabled ? MGR_NOS3_EPS_SWITCH_ON : MGR_NOS3_EPS_SWITCH_OFF;
    return MGR_FinishModeCommand(msg, GENERIC_EPS_SWITCH_CC);
}

static bool MGR_SendTrackerMode(bool enabled)
{
    bool first;
    bool second;

    if (enabled)
    {
        first  = MGR_SendTrackerPower(true);
        second = MGR_SendToggle(GENERIC_STAR_TRACKER_CMD_MID, GENERIC_STAR_TRACKER_ENABLE_CC);
    }
    else
    {
        first  = MGR_SendToggle(GENERIC_STAR_TRACKER_CMD_MID, GENERIC_STAR_TRACKER_DISABLE_CC);
        second = MGR_SendTrackerPower(false);
    }
    return first && second;
}

static bool MGR_SendAdcsMode(uint8 mode)
{
    Generic_ADCS_Mode_cmd_t cmd;
    CFE_MSG_Message_t      *msg = CFE_MSG_PTR(cmd.CmdHeader);

    if (CFE_MSG_Init(msg, CFE_SB_ValueToMsgId(GENERIC_ADCS_CMD_MID), sizeof(cmd)) != CFE_SUCCESS)
    {
        return false;
    }
    cmd.Mode = mode;
    return MGR_FinishModeCommand(msg, GENERIC_ADCS_SET_MODE_CC);
}

static void MGR_RecordModeCommand(MGR_ModeCfg_tlm_t *config, uint32 bit, bool sent)
{
    config->Mapped |= bit;
    if (sent)
    {
        config->Sent |= bit;
    }
    else
    {
        config->Failed |= bit;
    }
}

static void MGR_ApplyNos3Outputs(MGR_ModeCfg_tlm_t *config, uint8 previous_attitude)
{
    const bool wheels_on  = (config->DesiredOn & MGR_CFG_REACTION_WHEELS) != 0;
    const bool torquer_on = (config->DesiredOn & MGR_CFG_MAGNETORQUERS) != 0;
    const bool tracker_on = (config->DesiredOn & MGR_CFG_STAR_TRACKER) != 0;
    bool       wheels_sent = true;

    for (uint8 wheel = 0; wheel < MGR_NOS3_WHEEL_COUNT; ++wheel)
    {
        wheels_sent = MGR_SendWheelMode(wheel, wheels_on) && wheels_sent;
    }
    MGR_RecordModeCommand(config, MGR_CFG_REACTION_WHEELS, wheels_sent);
    MGR_RecordModeCommand(config, MGR_CFG_MAGNETORQUERS,
                          MGR_SendToggle(GENERIC_TORQUER_CMD_MID,
                                         torquer_on ? GENERIC_TORQUER_ENABLE_CC : GENERIC_TORQUER_DISABLE_CC));
    MGR_RecordModeCommand(config, MGR_CFG_STAR_TRACKER, MGR_SendTrackerMode(tracker_on));
    MGR_RecordModeCommand(config, MGR_CFG_IMU, MGR_SendToggle(GENERIC_IMU_CMD_MID, GENERIC_IMU_ENABLE_CC));
    MGR_RecordModeCommand(config, MGR_CFG_MAGNETOMETER, MGR_SendToggle(GENERIC_MAG_CMD_MID, GENERIC_MAG_ENABLE_CC));
    MGR_RecordModeCommand(config, MGR_CFG_HEATER_CONTROL, MGR_SendToggle(THERMAL_CMD_MID, THERMAL_ENABLE_CC));

    if (config->Attitude == MGR_ATTITUDE_RATE_DAMPING)
    {
        MGR_RecordModeCommand(config, MGR_CFG_ATTITUDE_COMMAND, MGR_SendAdcsMode(BDOT_MODE));
    }
    else if (config->Attitude == MGR_ATTITUDE_COARSE_SUN)
    {
        MGR_RecordModeCommand(config, MGR_CFG_ATTITUDE_COMMAND, MGR_SendAdcsMode(SUNSAFE_MODE));
    }
    else if (previous_attitude == MGR_ATTITUDE_RATE_DAMPING)
    {
        /* Use the available Sun controller to stop Bdot. Fine Sun pointing and slew remain unmapped. */
        MGR_RecordModeCommand(config, MGR_CFG_SIM_STOP_BDOT, MGR_SendAdcsMode(SUNSAFE_MODE));
    }
}
#endif

uint8 MGR_SelectBootMode(uint8 saved_mode, bool canonical_safe)
{
    /* Persisted state cannot restore operational permissions after boot. */
    return (canonical_safe || saved_mode == MGR_SAFE_MODE) ? MGR_SAFE_MODE : MGR_SAFE_REBOOT_MODE;
}

void MGR_ApplyModeOutputs(uint8 mode)
{
    MGR_ModeCfg_tlm_t *config = &MGR_AppData.ModeConfig;
#if MGR_CFG_NOS3_MODE_OUTPUTS
    const uint8 previous_attitude = config->Attitude;
#endif

    config->DesiredOn = MGR_CFG_BUS_OBC | MGR_CFG_SOH_STORAGE | MGR_CFG_IMU | MGR_CFG_MAGNETOMETER |
                        MGR_CFG_HEATER_CONTROL | MGR_CFG_GROUND_COMMAND | MGR_CFG_SOH_DOWNLINK | MGR_CFG_EPS;
    config->Mapped         = 0;
    config->Sent           = 0;
    config->Failed         = 0;
    config->SpacecraftMode = mode;

    switch (mode)
    {
        case MGR_IDLE_MODE:
            config->DesiredOn |= MGR_CFG_EXPERIMENT_STORE | MGR_CFG_REACTION_WHEELS | MGR_CFG_MAGNETORQUERS |
                                 MGR_CFG_STAR_TRACKER | MGR_CFG_EXPERIMENT_ACCESS;
            config->Attitude = MGR_ATTITUDE_FINE_SUN;
            if (MGR_AppData.Detumbling)
            {
                config->DesiredOn &= ~(MGR_CFG_STAR_TRACKER | MGR_CFG_EXPERIMENT_ACCESS);
                config->Attitude = MGR_ATTITUDE_RATE_DAMPING;
            }
            break;
        case MGR_SCIENCE_MODE:
            config->DesiredOn |= MGR_CFG_PAY_OBC | MGR_CFG_PAY_LINK | MGR_CFG_EXPERIMENT_STORE |
                                 MGR_CFG_REACTION_WHEELS | MGR_CFG_DCE | MGR_CFG_MSS_LSS;
            config->Attitude = MGR_ATTITUDE_SLEW;
            /* Test plans control the camera/LED pair; Experiment alone leaves both off. */
            break;
        default:
            /* Apply the same restrictive configuration to both Safe states and any legacy reboot state. */
            config->DesiredOn |= MGR_CFG_MAGNETORQUERS;
            config->Attitude = MGR_ATTITUDE_COARSE_SUN;
            break;
    }

#if MGR_CFG_NOS3_MODE_OUTPUTS
    MGR_ApplyNos3Outputs(config, previous_attitude);
#endif
}
