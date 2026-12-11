/************************************************************************
** File: dce_events.h
**
** Purpose:
**  DCE app event IDs.
**
*************************************************************************/
#ifndef DCE_EVENTS_H
#define DCE_EVENTS_H

#define DCE_RESERVED_EID        0
#define DCE_STARTUP_INF_EID     1
#define DCE_LEN_ERR_EID         2
#define DCE_PIPE_ERR_EID        3
#define DCE_SUB_ERR_EID         4
#define DCE_PROCESS_CMD_ERR_EID 5
#define DCE_CMD_ERR_EID         6
#define DCE_NOOP_INF_EID        7
#define DCE_RESET_INF_EID       8
#define DCE_TABLE_ERR_EID       9
#define DCE_ENABLE_INF_EID      10
#define DCE_ENABLE_ERR_EID      11
#define DCE_DISABLE_INF_EID     12
#define DCE_DISABLE_ERR_EID     13
#define DCE_SOURCE_INF_EID      14
#define DCE_WHEEL_CMD_INF_EID   15
#define DCE_WHEEL_CMD_ERR_EID   16
#define DCE_FAULT_ERR_EID       17
#define DCE_CTRL_TIMEOUT_EID    18
#define DCE_TORQUE_END_INF_EID  19
#define DCE_SAFE_INF_EID        20
#define DCE_LINK_ERR_EID        21 /* Filtered: link errors can repeat every cycle */
#define DCE_ENCODE_ERR_EID      22 /* Filtered */
#define DCE_CTRL_REJECT_EID     23 /* Filtered */
#define DCE_LAYOUT_ERR_EID      24 /* Filtered */
#define DCE_TASK_ERR_EID        25
#define DCE_MODE_BLOCKED_EID    26

#endif /* DCE_EVENTS_H */
