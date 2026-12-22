#ifndef FENESTRA_DEBUG_CONTROL_H
#define FENESTRA_DEBUG_CONTROL_H
#include <stdint.h>
#include "fenestra_services.h"
#include "z63_debug_bridge.h"
struct FxZ63PortState;

/* Plan A on-card debug business service. M6GA-Fenestra keeps only the fixed
 * PTP hook/trampoline, APP_READY/preimage/recovery gates and typed primitives;
 * the M6GA-Plugins debug_bridge WLM owns FDBG framing, idempotency, state
 * machine, menu text and response orchestration. All messages are fixed-size
 * pointer-free records carried in FxServiceExchange (ABI 1, 768 bytes). */
#define FX_Z63_DEBUG_CONTROL_BINDING "camera.debug.control"
#define FX_Z63_DEBUG_CONTROL_VERSION 1u
#define FX_Z63_DEBUG_CONTROL_ABI 1u
/* PTP_NEXT request frame (32..544 B) and PTP_COMMIT response payload (<=736 B). */
#define FX_Z63_DEBUG_CONTROL_FRAME_MAX 544u
#define FX_Z63_DEBUG_CONTROL_PAYLOAD_MAX 736u
/* Maximum complete FDBR response frame the service accepts for PTP_COMMIT. */
#define FX_Z63_DEBUG_CONTROL_RESPONSE_MAX 768u
/* Set in FxZ63DebugControlPtpRequest.reserved when the queued frame exceeds
 * the 768 B EL0 mailbox and stays in Port RAM for BULK_EXEC. */
#define FX_Z63_DEBUG_CONTROL_FLAG_BULK 1u
/* Number of raw directory entries returned per FS_RAW_DIR call (8 + 11*64 = 712 B). */
#define FX_Z63_DEBUG_RAW_DIR_PAGE 11u

enum {
    FX_Z63_DEBUG_CONTROL_STATUS = 1u,
    FX_Z63_DEBUG_CONTROL_ENABLE,
    FX_Z63_DEBUG_CONTROL_DISABLE,
    FX_Z63_DEBUG_CONTROL_PTP_NEXT,
    FX_Z63_DEBUG_CONTROL_PTP_COMMIT,
    FX_Z63_DEBUG_CONTROL_PTP_DROP,
    FX_Z63_DEBUG_CONTROL_REGISTERS,
    FX_Z63_DEBUG_CONTROL_READ_MEMORY,
    FX_Z63_DEBUG_CONTROL_MODULES,
    FX_Z63_DEBUG_CONTROL_LOGS,
    FX_Z63_DEBUG_CONTROL_MENU,
    FX_Z63_DEBUG_CONTROL_CONFIG_GET,
    FX_Z63_DEBUG_CONTROL_CONFIG_SET,
    FX_Z63_DEBUG_CONTROL_REMOTE_KEY,
    FX_Z63_DEBUG_CONTROL_REMOTE_TOGGLE,
    FX_Z63_DEBUG_CONTROL_REMOTE_TEST,
    FX_Z63_DEBUG_CONTROL_PROBE_WRITE,
    FX_Z63_DEBUG_CONTROL_PROBE_READ,
    FX_Z63_DEBUG_CONTROL_GATE_GET,
    FX_Z63_DEBUG_CONTROL_GATE_SET,
    FX_Z63_DEBUG_CONTROL_TRIGGER,
    FX_Z63_DEBUG_CONTROL_ACK_TRIGGER,
    FX_Z63_DEBUG_CONTROL_DIAG_DUMP,
    FX_Z63_DEBUG_CONTROL_DIAG_READ,
    FX_Z63_DEBUG_CONTROL_FLAG_CLEAR,
    FX_Z63_DEBUG_CONTROL_FS_STAT,
    FX_Z63_DEBUG_CONTROL_FS_READ_CHUNK,
    FX_Z63_DEBUG_CONTROL_FS_WRITE_BEGIN,
    FX_Z63_DEBUG_CONTROL_FS_WRITE_CHUNK,
    FX_Z63_DEBUG_CONTROL_FS_WRITE_COMMIT,
    FX_Z63_DEBUG_CONTROL_FS_WRITE_ABORT,
    FX_Z63_DEBUG_CONTROL_FS_LIST,
    FX_Z63_DEBUG_CONTROL_FS_DELETE,
    FX_Z63_DEBUG_CONTROL_FS_BACKUPS,
    FX_Z63_DEBUG_CONTROL_FS_ROLLBACK,
    FX_Z63_DEBUG_CONTROL_FS_AUDIT,
    FX_Z63_DEBUG_CONTROL_UI_TAP,
    FX_Z63_DEBUG_CONTROL_UI_GOTO,
    FX_Z63_DEBUG_CONTROL_UI_STATE,
    FX_Z63_DEBUG_CONTROL_CAPS,
    FX_Z63_DEBUG_CONTROL_BULK_EXEC,
    FX_Z63_DEBUG_CONTROL_FS_RAW_DIR,
};
/* Typed command envelope. arg0/address/arg1 are the scalar operands exposed
 * by FDBG; payload holds at most one FS chunk or a file name/record. */
typedef struct {
    uint32_t command, arg0, arg1, bytes;
    uint64_t address;
    uint8_t payload[512];
} FxZ63DebugControlCall;
_Static_assert(sizeof(FxZ63DebugControlCall) == 536u, "debug control call ABI");

typedef struct {
    uint64_t session;
    uint32_t generation, request_id, frame_bytes, result, reserved;
    uint8_t frame[FX_Z63_DEBUG_CONTROL_FRAME_MAX];
} FxZ63DebugControlPtpRequest;
_Static_assert(sizeof(FxZ63DebugControlPtpRequest) <= FX_SERVICE_BYTES,
               "debug control PTP request fits service exchange");

typedef struct {
    uint64_t session;
    uint32_t generation, request_id, status, payload_bytes;
    uint8_t payload[FX_Z63_DEBUG_CONTROL_PAYLOAD_MAX];
} FxZ63DebugControlPtpCommit;
_Static_assert(sizeof(FxZ63DebugControlPtpCommit) <= FX_SERVICE_BYTES,
               "debug control PTP commit fits service exchange");

typedef struct {
    uint64_t session;
    uint32_t generation, request_id, reserved;
} FxZ63DebugControlPtpDrop;
_Static_assert(sizeof(FxZ63DebugControlPtpDrop) == 24u, "debug control PTP drop ABI");

typedef struct {
    uint64_t session, address;
    uint32_t generation, request_id, opcode, echoed_id;
    uint32_t arg0, arg1, bytes, reserved;
    uint8_t payload[128];
} FxZ63DebugControlBulkExec;
_Static_assert(sizeof(FxZ63DebugControlBulkExec) <= FX_SERVICE_BYTES,
               "debug control bulk exec fits service exchange");

typedef struct {
    uint32_t total, count;
    FxZ63DebugFsListEntry entries[FX_Z63_DEBUG_RAW_DIR_PAGE];
} FxZ63DebugRawDirPage;
_Static_assert(sizeof(FxZ63DebugRawDirPage) <= FX_SERVICE_BYTES,
               "debug control raw dir page fits service exchange");

/* Port-side typed command entry point (also exercised by host fixtures). */
uint32_t fx_z63_debug_control_call(struct FxZ63PortState *state, const FxZ63DebugControlCall *call,
                               const uint8_t *payload, uint32_t payload_bytes,
                               uint8_t *out, uint32_t capacity, uint32_t *out_bytes);
uint32_t fx_z63_debug_control_bulk_exec(struct FxZ63PortState *state,
                                        const FxZ63DebugControlBulkExec *exec,
                                        uint32_t *ptp_rc_out);

#endif
