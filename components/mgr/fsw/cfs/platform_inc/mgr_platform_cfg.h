/************************************************************************
** File:
**   $Id: mgr_platform_cfg.h  $
**
** Purpose:
**  Define mgr Platform Configuration Parameters
**
** Notes:
**
*************************************************************************/
#ifndef _MGR_PLATFORM_CFG_H_
#define _MGR_PLATFORM_CFG_H_

/*
** Default MGR Configuration
*/
#ifndef MGR_CFG
#define MGR_CFG_REBOOT_TIME_TIC_OFFSET 0
#define MGR_CFG_FILE_PATH              "/data/mgr.bin"
#endif

#ifndef MGR_CFG_RESTORE_LOCAL_TIME
#define MGR_CFG_RESTORE_LOCAL_TIME 1
#endif

/* Hardware bindings remain disabled until the mission wiring is verified. */
#ifndef MGR_CFG_NOS3_MODE_OUTPUTS
#define MGR_CFG_NOS3_MODE_OUTPUTS 0
#endif

#ifndef MGR_CFG_CANONICAL_SAFE_BOOT
#define MGR_CFG_CANONICAL_SAFE_BOOT 0
#endif

#endif /* _MGR_PLATFORM_CFG_H_ */
