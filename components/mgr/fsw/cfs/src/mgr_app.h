/*******************************************************************************
** File: mgr_app.h
**
** Purpose:
**   This is the main header file for the MGR application.
**
*******************************************************************************/
#ifndef _MGR_APP_H_
#define _MGR_APP_H_

/*
** Include Files
*/
#include "cfe.h"
#include "device_cfg.h"
#include "mgr_events.h"
#include "mgr_platform_cfg.h"
#include "mgr_perfids.h"
#include "mgr_msg.h"
#include "mgr_msgids.h"
#include "mgr_version.h"

/*
** Specified pipe depth - how many messages will be queued in the pipe
*/
#define MGR_PIPE_DEPTH 32

/*
** Science Status
*/
#define SS_SCIENCE_OFF           0
#define SS_SCIENCE_INITIALIZED   1
#define SS_SCIENCE_OVER_AK       2
#define SS_SCIENCE_OVER_CONUS    3
#define SS_SCIENCE_OVER_HI       4
#define SS_NO_SCIENCE_LEFT_AK    5
#define SS_NO_SCIENCE_LEFT_CONUS 6
#define SS_NO_SCIENCE_LEFT_HI    7
#define SS_NO_SCIENCE_LOW_POWER  8
#define SS_NO_SCIENCE_RECHARGED  9
#define SS_EXITED_SCIENCE_MODE   10

/*
** MGR global data structure
** The cFE convention is to put all global app data in a single struct.
** This struct is defined in the `mgr_app.h` file with one global instance
** in the `.c` file.
*/
typedef struct
{
    /*
    ** Housekeeping telemetry packet
    ** Each app defines its own packet which contains its OWN telemetry
    */
    MGR_Hk_tlm_t HkTelemetryPkt; /* MGR Housekeeping Telemetry Packet */
    MGR_ModeCfg_tlm_t ModeConfig;
    bool              Detumbling;
    bool              PlannedSafeReboot;
    uint64            CheckoutExpiresMs;
    uint64            ExperimentDeadlineMs;

    /*
    ** Operational data  - not reported in housekeeping
    */
    CFE_MSG_Message_t *MsgPtr;    /* Pointer to msg received on software bus */
    CFE_SB_PipeId_t    CmdPipe;   /* Pipe Id for HK command pipe */
    uint32             RunStatus; /* App run status for controlling the application state */

} MGR_AppData_t;

/*
** Exported Data
** Extern the global struct in the header for the Unit Test Framework (UTF).
*/
extern MGR_AppData_t MGR_AppData; /* MGR App Data */

/*
**
** Local function prototypes.
**
** Note: Except for the entry point (MGR_AppMain), these
**       functions are not called from any other source module.
*/
void  MGR_AppMain(void);
int32 MGR_AppInit(void);
void  MGR_ProcessCommandPacket(void);
void  MGR_ProcessGroundCommand(void);
void  MGR_ProcessTelemetryRequest(void);
void  MGR_ReportHousekeeping(void);
void  MGR_ResetCounters(void);
void  MGR_SaveHkFile(void);
void  MGR_RestoreHkFile(void);
int32 MGR_VerifyCmdLength(CFE_MSG_Message_t *msg, uint16 expected_length);
void  MGR_ApplyModeOutputs(uint8 mode);
uint8 MGR_SelectBootMode(uint8 saved_mode, bool canonical_safe);
void  MGR_CheckExperimentDeadline(uint64 now_ms);

#endif /* _MGR_APP_H_ */
