/*******************************************************************************
** File:
**   mgr_msg.h
**
** Purpose:
**  Define MGR application commands and telemetry messages
**
*******************************************************************************/
#ifndef _MGR_MSG_H_
#define _MGR_MSG_H_

#include "cfe.h"

/*
** Ground Command Codes
*/
#define MGR_NOOP_CC           0
#define MGR_RESET_COUNTERS_CC 1
#define MGR_SET_MODE_CC       2
#define MGR_REBOOT_PREP_CC    3

#define MGR_SCI_PASS_INC_CC      4
#define MGR_SCI_PASS_RESET_CC    5
#define MGR_SET_AK_CC            6
#define MGR_SET_CONUS_CC         7
#define MGR_SET_HI_CC            8
#define MGR_UPDATE_SCI_STATUS_CC 9
#define MGR_EXIT_SAFE_CC         10 /* Dedicated operator command; never issue from an onboard sequence. */
#define MGR_NOS3_TEST_TRANSITION_CC 11 /* Simulator stimulus. The MK3 rejects it. */
#define MGR_ABORT_EXPERIMENT_CC     12

#define MGR_TEST_CHECKOUT_READY      1
#define MGR_TEST_EXPERIMENT_COMPLETE 2
#define MGR_TEST_DETUMBLE_BEGIN      3
#define MGR_TEST_DETUMBLE_COMPLETE   4

/*
** Telemetry Request Command Codes
*/
#define MGR_REQ_HK_TLM 0

/* Spacecraft modes shared with housekeeping subscribers. */
#define MGR_SAFE_MODE           1
#define MGR_SAFE_REBOOT_MODE    2
#define MGR_SCIENCE_MODE        3 /* Experiment */
#define MGR_SCIENCE_REBOOT_MODE 4 /* Legacy simulation command value */
#define MGR_IDLE_MODE           5

/* The Table 18 attitude request. Detumble is a subordinate ADCS state. */
#define MGR_ATTITUDE_FINE_SUN   1
#define MGR_ATTITUDE_SLEW       2
#define MGR_ATTITUDE_COARSE_SUN 3
#define MGR_ATTITUDE_RATE_DAMPING 4

/* Bit assignments for the Table 18 configuration packet. */
#define MGR_CFG_BUS_OBC           (1u << 0)
#define MGR_CFG_PAY_OBC           (1u << 1)
#define MGR_CFG_PAY_LINK          (1u << 2)
#define MGR_CFG_SOH_STORAGE       (1u << 3)
#define MGR_CFG_EXPERIMENT_STORE  (1u << 4)
#define MGR_CFG_REACTION_WHEELS   (1u << 5)
#define MGR_CFG_MAGNETORQUERS     (1u << 6)
#define MGR_CFG_STAR_TRACKER      (1u << 7)
#define MGR_CFG_IMU               (1u << 8)
#define MGR_CFG_MAGNETOMETER      (1u << 9)
#define MGR_CFG_DCE               (1u << 10)
#define MGR_CFG_MSS_LSS           (1u << 11)
#define MGR_CFG_CAMERA            (1u << 12)
#define MGR_CFG_LED               (1u << 13)
#define MGR_CFG_HEATER_CONTROL    (1u << 14)
#define MGR_CFG_GROUND_COMMAND    (1u << 15)
#define MGR_CFG_SOH_DOWNLINK      (1u << 16)
#define MGR_CFG_EXPERIMENT_ACCESS (1u << 17) /* Idle eligibility, not an open downlink gate */
#define MGR_CFG_EPS               (1u << 18) /* EPS, battery, and solar panels */
#define MGR_CFG_ATTITUDE_COMMAND  (1u << 19) /* Mapped/sent result for Attitude */
#define MGR_CFG_SIM_STOP_BDOT     (1u << 20) /* Simulator recovery fallback, independent of desired attitude */

typedef struct
{
    CFE_MSG_TelemetryHeader_t TlmHeader;
    uint32                    DesiredOn;
    uint32                    Mapped;
    uint32                    Sent;
    uint32                    Failed;
    uint8                     Attitude;
    uint8                     SpacecraftMode;
} __attribute__((packed)) MGR_ModeCfg_tlm_t;

/*
** Generic "no arguments" command type definition
*/
typedef struct
{
    /* Every command requires a header used to identify it */
    CFE_MSG_CommandHeader_t CmdHeader;

} MGR_NoArgs_cmd_t;

/*
** Set mode command type definition
*/
typedef struct
{
    /* Every command requires a header used to identify it */
    CFE_MSG_CommandHeader_t CmdHeader;
    uint8                   U8;

} MGR_U8_cmd_t;

/* The watchdog probe supplies a challenge and accepts only its matching reply. */
typedef struct
{
    CFE_MSG_CommandHeader_t CmdHeader;
    uint32                  Challenge;
} MGR_WatchdogReq_cmd_t;

typedef struct
{
    CFE_MSG_TelemetryHeader_t TlmHeader;
    uint32                    Challenge;
} MGR_WatchdogAck_tlm_t;

/*
** MGR housekeeping type definition
*/
typedef struct
{
    CFE_MSG_TelemetryHeader_t TlmHeader;
    uint8                     CommandErrorCount;
    uint8                     CommandCount;
    uint8                     SpacecraftMode;
    uint16                    BootCounter;
    uint16                    AnomRebootCtr;
    int64                     TimeTics;
    uint8                     ScienceStatus;
    uint16                    SciPassCount;
    uint8                     AkConfig;
    uint8                     ConusConfig;
    uint8                     HiConfig;

} __attribute__((packed)) MGR_Hk_tlm_t;
#define MGR_HK_TLM_LNGTH sizeof(MGR_Hk_tlm_t)

#endif /* _MGR_MSG_H_ */
