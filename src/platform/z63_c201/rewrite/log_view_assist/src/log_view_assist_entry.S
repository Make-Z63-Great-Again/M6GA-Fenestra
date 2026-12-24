// Entries for the two hook places. The displaced words come from log_view_assist_firmware.h; neither is
// PC-relative. fx_stock_rwva_*_resume is the instruction after the hook place.
#include "log_view_assist_firmware.h"
    .include "rw_veneer.inc"
    RW_PROBE rwva_entry_full, rwva_on_full_select, fx_stock_rwva_full_resume, .inst RWVA_FW_FULL_SITE_WORD
    RW_PROBE rwva_entry_matrix, rwva_on_matrix_select, fx_stock_rwva_matrix_resume, .inst RWVA_FW_MATRIX_SITE_WORD
    .section .note.GNU-stack,"",%progbits
