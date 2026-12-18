#ifndef FENESTRA_Z63_DEBUG_BRIDGE_H
#define FENESTRA_Z63_DEBUG_BRIDGE_H
#include <stddef.h>
#include <stdint.h>

#define FX_Z63_DEBUG_BINDING "z63.debug.bridge"
#define FX_Z63_DEBUG_BINDING_VERSION 1u
#define FX_Z63_DEBUG_PROTOCOL_VERSION 1u
#define FX_Z63_DEBUG_HEADER 32u
#define FX_Z63_DEBUG_MAX_DATA 768u
#define FX_Z63_DEBUG_MEMORY_CHUNK 512u
#define FX_Z63_DEBUG_LOG_SLOTS 16u
#define FX_Z63_DEBUG_LOG_BYTES 48u
#define FX_Z63_DEBUG_LOG_RECORD 64u
#define FX_Z63_DEBUG_MODULE_PAGE 8u
#define FX_Z63_DEBUG_MODULE_RECORD 64u
#define FX_Z63_DEBUG_RAM_BEGIN UINT64_C(0xa00000000)
#define FX_Z63_DEBUG_RAM_END UINT64_C(0xa40000000)

enum {
    FX_Z63_DEBUG_BIND_STATUS = 1u,
    FX_Z63_DEBUG_BIND_ENABLE,
    FX_Z63_DEBUG_BIND_DISABLE,
    FX_Z63_DEBUG_BIND_POLL,
    FX_Z63_DEBUG_BIND_ACK_TRIGGER,
};
typedef struct {
    uint32_t version, enable, attached, trigger_sequence;
    uint32_t trigger_action, completed_sequence, completed_result, reserved;
} FxZ63DebugBindingStatus;
_Static_assert(sizeof(FxZ63DebugBindingStatus) == 32u, "Z63 debug binding status ABI");
typedef struct {
    uint32_t sequence, result;
} FxZ63DebugTriggerAck;
_Static_assert(sizeof(FxZ63DebugTriggerAck) == 8u, "Z63 debug trigger acknowledgement ABI");

enum {
    FX_Z63_DEBUG_STATUS = 1u,
    FX_Z63_DEBUG_REGISTERS,
    FX_Z63_DEBUG_READ_MEMORY,
    FX_Z63_DEBUG_MODULES,
    FX_Z63_DEBUG_LOGS,
    FX_Z63_DEBUG_MENU,
    FX_Z63_DEBUG_TRIGGER,
    FX_Z63_DEBUG_WRITE_MEMORY = 9u,
};
enum {
    FX_Z63_DEBUG_OK = 0u,
    FX_Z63_DEBUG_ARGUMENT,
    FX_Z63_DEBUG_BUSY,
    FX_Z63_DEBUG_UNSUPPORTED,
    FX_Z63_DEBUG_INTEGRITY,
    FX_Z63_DEBUG_DENIED,
    FX_Z63_DEBUG_BOUNDS,
    FX_Z63_DEBUG_STALE,
    FX_Z63_DEBUG_NOT_READY,
};
enum {
    FX_Z63_DEBUG_TRIGGER_SELFTEST = 1u,
    FX_Z63_DEBUG_TRIGGER_UI_REFRESH,
};

typedef struct {
    char name[16];
    uint8_t digest[32];
    uint32_t phase, entered, ui_puts, bytes;
} FxZ63DebugModule;
_Static_assert(sizeof(FxZ63DebugModule) == FX_Z63_DEBUG_MODULE_RECORD,
               "Z63 debug module record ABI");
typedef struct {
    uint64_t page_identity, descriptor;
    uint32_t installed, rows, catalog, reserved;
} FxZ63DebugMenu;
_Static_assert(sizeof(FxZ63DebugMenu) == 32u, "Z63 debug menu record ABI");

typedef struct {
    uint32_t protocol, read_only, write_enabled, enabled;
    uint32_t attached, module_count, module_active, log_count;
    uint32_t log_dropped, trigger_sequence, completed_sequence, completed_result;
    uint32_t menu_ready, preimage_ok;
} FxZ63DebugStatus;
_Static_assert(sizeof(FxZ63DebugStatus) == 56u, "Z63 debug status ABI");

typedef struct {
    uint32_t sequence, time_ms, level, bytes;
    char text[FX_Z63_DEBUG_LOG_BYTES];
} FxZ63DebugLog;
_Static_assert(sizeof(FxZ63DebugLog) == FX_Z63_DEBUG_LOG_RECORD,
               "Z63 debug log record ABI");
typedef struct {
    FxZ63DebugLog logs[FX_Z63_DEBUG_LOG_SLOTS];
    uint32_t log_head, log_count, log_dropped, next_log_sequence;
    uint32_t trigger_sequence, trigger_pending, trigger_action;
    uint32_t trigger_completed, trigger_result;
    uint32_t enabled, attached, preimage_ok, menu_ready;
} FxZ63DebugState;

typedef struct {
    void *context;
    uint32_t (*time_ms)(void *);
    uint32_t (*registers)(void *, uint64_t values[10]);
    uint32_t (*read_memory)(void *, uint64_t address, uint8_t *out, uint32_t bytes);
    uint32_t (*module_count)(void *);
    uint32_t (*module_get)(void *, uint32_t index, FxZ63DebugModule *out);
    uint32_t (*menu_get)(void *, FxZ63DebugMenu *out);
} FxZ63DebugBackend;

void fx_z63_debug_init(FxZ63DebugState *);
void fx_z63_debug_log(FxZ63DebugState *, uint32_t level, uint32_t time_ms, const char *text);
void fx_z63_debug_binding_status(const FxZ63DebugState *, FxZ63DebugBindingStatus *);
uint32_t fx_z63_debug_queue_trigger(FxZ63DebugState *, uint32_t action);
uint32_t fx_z63_debug_ack_trigger(FxZ63DebugState *, uint32_t sequence, uint32_t result);
uint32_t fx_z63_debug_request(FxZ63DebugState *, const FxZ63DebugBackend *, const uint8_t *input,
                              uint32_t input_bytes, uint8_t *output, uint32_t capacity,
                              uint32_t *output_bytes);
#endif
