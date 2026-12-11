/*******************************************************************************
** File: dce_tbl.h
**
** Purpose:
**   Layout of the DCE configuration table (DCE.Config). The default image is
**   fsw/cfs/tables/dce_config_tbl.c; a mission overrides it with
**   cfg/<mission defs>/tables/dce_config_tbl.c.
**
*******************************************************************************/
#ifndef DCE_TBL_H
#define DCE_TBL_H

#include "common_types.h"

#define DCE_CONFIG_TABLE_NAME "Config"
#define DCE_CONFIG_TABLE_FILE "/cf/dce_config_tbl.tbl"

typedef struct
{
    uint8  Generation;        /* 3 or 4: which DCE protocol to speak */
    uint8  NumWheels;         /* Wheels 1..NumWheels are used; others are held idle */
    uint16 PollHz;            /* Link cycles per second: one write and one telemetry read each */
    uint16 CtrlTimeoutMs;     /* CONTROLLER source: hold speeds if no request for this long */
    uint16 LinkTimeoutMs;     /* Latch a link fault after this long without a good reply */
    uint16 ReplyTimeoutMs;    /* Give up on one telemetry reply after this long */
    uint16 ModeRetryMs;       /* Minimum spacing between repeated wheel mode commands */
    uint16 MaxTorqueTestSec;  /* Longest ground torque test */
    uint16 Spare;
    float  MaxRpm;            /* Speed setpoints are limited to +/- this */
    float  MaxRampRpmPerSec;  /* Fastest setpoint ramp */
    float  OverspeedRpm;      /* Measured speed above this latches a fault; must exceed MaxRpm */
    float  MaxTestTorqueNm;   /* Largest ground torque test command */
} DCE_Config_t;

#endif /* DCE_TBL_H */
