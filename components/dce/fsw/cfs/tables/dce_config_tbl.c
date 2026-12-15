/*******************************************************************************
** File: dce_config_tbl.c
**
** Purpose:
**   Default DCE configuration table. Limits are conservative bench values
**   for the RW4 wheels on the FlatSat Gen 3 DCE; raise them only with the
**   wheel datasheet in hand.
**
*******************************************************************************/
#include "cfe_tbl_filedef.h"
#include "dce_tbl.h"

DCE_Config_t DCE_ConfigTbl = {
    .Generation       = 3,
    .NumWheels        = 4,
    .PollHz           = 20,   /* Leaves margin for one write and one telemetry read per cycle */
    .CtrlTimeoutMs    = 500,
    .LinkTimeoutMs    = 1000,
    .ReplyTimeoutMs   = 60,   /* Well above the telemetry reply's time on the wire */
    .ModeRetryMs      = 500,
    .MaxTorqueTestSec = 30,
    .Spare            = 0,
    .MaxRpm           = 3000.0f,
    .MaxRampRpmPerSec = 500.0f,
    .OverspeedRpm     = 3500.0f,
    .MaxTestTorqueNm  = 0.005f,
};

CFE_TBL_FILEDEF(DCE_ConfigTbl, DCE.Config, DCE configuration, dce_config_tbl.tbl)
