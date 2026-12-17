#include "cfe.h"
#include "cfe_tbl_filedef.h"
#include "ds_platform_cfg.h"
#include "ds_extern_typedefs.h"

DS_DestFileTable_t DS_DestFileTable = {
    .Descriptor = "MK3 MGR housekeeping files",
    .File = {
        {
            /* The pc-linux PSP maps /cf to the release's cpu1/cf directory. */
            .Pathname = "/cf",
            /* Keep the basename, 13-digit timestamp and extension under OS_MAX_FILE_NAME. */
            .Basename = "hk-",
            .Extension = ".ds",
            .FileNameType = DS_BY_TIME,
            .EnableState = DS_ENABLED,
            .MaxFileSize = 1024 * 1024,
            .MaxFileAge = 60 * 60,
        },
    },
};

CFE_TBL_FILEDEF(DS_DestFileTable, DS.FILE_TBL, DS Destination File Table, ds_file_tbl.tbl)
