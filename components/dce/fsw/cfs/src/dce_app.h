/*******************************************************************************
** File: dce_app.h
**
** Purpose:
**   DCE app: commands the BCT DCE reaction wheel drive over RS-422.
**   Design: docs/DCE_APP_DESIGN.md.
**
**   The main task handles Software Bus commands. A child link task owns the
**   serial port: each cycle it sends at most one write and one telemetry
**   read. DCE_AppData.Mutex guards Wheels and the counters both tasks touch.
**
*******************************************************************************/
#ifndef DCE_APP_H
#define DCE_APP_H

#include <stdatomic.h>

#include "cfe.h"
#include "hwlib.h"

#include "dce_events.h"
#include "dce_msg.h"
#include "dce_msgids.h"
#include "dce_perfids.h"
#include "dce_platform_cfg.h"
#include "dce_proto.h"
#include "dce_tbl.h"
#include "dce_version.h"
#include "dce_wheels.h"

#include "mgr_msg.h"
#include "mgr_msgids.h"

/* Link counters. Only the task running the link writes these. */
typedef struct
{
    uint32 LinkCycles;
    uint32 Writes;
    uint32 WriteErrors;
    uint32 EncodeErrors;
    uint32 Reads;
    uint32 RepliesOk;
    uint32 ReplyTimeouts;
    uint32 LayoutBad;
    uint32 BadCheck;
    uint32 BadFrame;
    uint32 UnexpectedBytes;
    uint8  LastReplyOk;
} DCE_LinkCounters_t;

typedef struct
{
    DCE_Hk_tlm_t    HkTlm;
    DCE_Wheel_tlm_t WheelTlm; /* Written by the link task under Mutex */

    CFE_MSG_Message_t *MsgPtr;
    CFE_SB_PipeId_t    CmdPipe;
    uint32             RunStatus;

    CFE_TBL_Handle_t TblHandle;
    osal_id_t        Mutex;
    osal_id_t        LinkExitSem;
    CFE_ES_TaskId_t  LinkTaskId;
    atomic_bool      LinkRun;

    /* Serial link; touched only by the link task once it runs */
    uart_info_t         Uart;
    DCE_Proto_Gen_t     Gen;
    DCE_Proto_Decoder_t Decoder;
    uint32              PeriodMs;
    uint32              GapMs;
    uint32              LastCycleMs;
    bool                FirstCycle;
    uint8               TxBuf[DCE_PROTO_MAX_REQUEST];
    uint8               RxBuf[128];
    DCE_LinkCounters_t  Link;

    /* Guarded by Mutex */
    DCE_Wheels_t       Wheels;
    DCE_LinkCounters_t LinkSnap;     /* Copy of Link for housekeeping */
    bool               LinkResetReq; /* RESET_COUNTERS asks the link task to zero Link */
} DCE_AppData_t;

extern DCE_AppData_t DCE_AppData;

/* dce_app.c */
void  DCE_AppMain(void);
int32 DCE_AppInit(void);
void  DCE_ProcessCommandPacket(void);
void  DCE_ProcessGroundCommand(void);
void  DCE_ProcessSpeedRequest(void);
void  DCE_ProcessMgrHk(void);
void  DCE_ReportHousekeeping(void);
void  DCE_ResetCounters(void);
void  DCE_Enable(void);
void  DCE_Disable(void);
int32 DCE_VerifyCmdLength(CFE_MSG_Message_t *msg, size_t expected_length);
int32 DCE_TableValidate(void *TblPtr);

/* dce_link.c */
uint32 DCE_NowMs(void);
int32  DCE_SendRequest(const uint8 *buf, int32 len);
int32  DCE_ReadReply(uint32 timeout_ms, DCE_Proto_Reply_t *reply);
bool   DCE_Ping(uint32 timeout_ms);
void   DCE_LinkCycle(void);
void   DCE_LinkTask(void);
void   DCE_LinkSnapshot(void);
void   DCE_LinkResetCounters(void);
int32  DCE_StartLinkTask(void);
void   DCE_StopLinkTask(void);

#endif /* DCE_APP_H */
