/************************************************************************
** File: dce_msgids.h
**
** Purpose:
**  DCE app message IDs. 0x1860 and above is the cFE global command range.
**
*************************************************************************/
#ifndef DCE_MSGIDS_H
#define DCE_MSGIDS_H

/* Commands */
#define DCE_CMD_MID       0x1852 /* Ground commands */
#define DCE_REQ_HK_MID    0x1853 /* Housekeeping request */
#define DCE_SPEED_REQ_MID 0x1854 /* Wheel speed requests from the attitude controller */

/* Telemetry */
#define DCE_HK_TLM_MID    0x0863
#define DCE_WHEEL_TLM_MID 0x0864 /* Published every link cycle */

#endif /* DCE_MSGIDS_H */
