#include "cfe.h"
#include "cfe_tbl_filedef.h"
#include "ds_platform_cfg.h"
#include "ds_extern_typedefs.h"
#include "mgr_msgids.h"

DS_FilterTable_t DS_FilterTable = {
    .Descriptor = "MK3 MGR housekeeping filter",
    .Packet = {
        {
            .MessageID = CFE_SB_MSGID_WRAP_VALUE(MGR_HK_TLM_MID),
            .Filter = {
                {
                    .FileTableIndex = 0,
                    .FilterType = DS_BY_COUNT,
                    .Algorithm_N = 1,
                    .Algorithm_X = 1,
                },
            },
        },
    },
};

CFE_TBL_FILEDEF(DS_FilterTable, DS.FILTER_TBL, DS Packet Filter Table, ds_filter_tbl.tbl)
