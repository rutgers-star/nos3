/************************************************************************
** File: dce_platform_cfg.h
**
** Purpose:
**  DCE app platform configuration. A platform overrides the serial device
**  by defining DCE_CFG and the DCE_CFG_* values in its cpu1_device_cfg.h.
**  Wheel count, limits, rates and the DCE generation live in the DCE.Config
**  table, not here.
**
*************************************************************************/
#ifndef DCE_PLATFORM_CFG_H
#define DCE_PLATFORM_CFG_H

#ifndef DCE_CFG
/* NOS3 has no DCE simulator; this placeholder never answers, so ENABLE fails cleanly. */
#define DCE_CFG_DEVICE_STRING "usart_29"
#define DCE_CFG_HANDLE        29
#endif

#define DCE_PIPE_DEPTH 32

/* Link child task */
#define DCE_LINK_TASK_NAME     "DCE_LINK"
#define DCE_LINK_TASK_STACK    16384
#define DCE_LINK_TASK_PRIORITY 75
#define DCE_LINK_EXIT_SEM_NAME "DCE_LINKSEM"
#define DCE_LINK_STOP_MS       1000 /* DISABLE waits this long for the link task to idle the wheels and stop */

/* ENABLE tries this many times for an answer before giving up */
#define DCE_PING_ATTEMPTS 3

#endif /* DCE_PLATFORM_CFG_H */
