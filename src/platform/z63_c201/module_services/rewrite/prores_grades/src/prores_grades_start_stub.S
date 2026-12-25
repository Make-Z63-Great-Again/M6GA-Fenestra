// Takes the place of the stock store of the encoder grade: rwpr_on_encoder_start
// may change the value in x8, then the same store is done here.
#include "prores_grades_firmware.h"
    .include "rw_veneer.inc"
    RW_PROBE rwpr_start_stub, rwpr_on_encoder_start, RWPR_START_RESUME, RWPR_START_DISPLACED
    .section .note.GNU-stack,"",%progbits
