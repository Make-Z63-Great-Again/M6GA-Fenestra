#include "z63_pixel_shift.h"
#include "../port.h"
#include "../save_diag.h"
#include "../../../card_boot_native.h"
#include "fenestra_memory.h"

#define FX_Z63_PIXEL_DIR_NOT_FOUND UINT32_C(0x80000010)
#define FX_Z63_PIXEL_DIR_END UINT32_C(0x80000030)
#define FX_Z63_PIXEL_PREF_KEY UINT32_C(0x02000601)
#define FX_Z63_PIXEL_RAW_BYTES 0x220u

#if defined(__aarch64__)
extern uint32_t fx_z63_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_directory_next(int32_t, void *);
extern uint32_t fx_z63_directory_close(int32_t);
extern uint32_t fx_z63_raw_setting_get(uint32_t);
static uint32_t dir_open(const char *path, int32_t *fd)
{
    return fx_z63_directory_open(path, fd);
}
static uint32_t dir_next(int32_t fd, void *entry)
{
    return fx_z63_directory_next(fd, entry);
}
static uint32_t dir_close(int32_t fd)
{
    return fx_z63_directory_close(fd);
}
static uint32_t preferred_raw(void)
{
    return fx_z63_raw_setting_get(FX_Z63_PIXEL_PREF_KEY);
}
#else
extern uint32_t fx_z63_test_pixel_shift_dir_open(const char *, int32_t *)
    __attribute__((weak));
extern uint32_t fx_z63_test_pixel_shift_dir_next(int32_t, void *)
    __attribute__((weak));
extern uint32_t fx_z63_test_pixel_shift_dir_close(int32_t)
    __attribute__((weak));
extern uint32_t fx_z63_test_pixel_shift_preferred(void)
    __attribute__((weak));
static uint32_t dir_open(const char *path, int32_t *fd)
{
    return fx_z63_test_pixel_shift_dir_open
        ? fx_z63_test_pixel_shift_dir_open(path, fd)
        : UINT32_C(0x80000001);
}
static uint32_t dir_next(int32_t fd, void *entry)
{
    return fx_z63_test_pixel_shift_dir_next
        ? fx_z63_test_pixel_shift_dir_next(fd, entry)
        : UINT32_C(0x80000001);
}
static uint32_t dir_close(int32_t fd)
{
    return fx_z63_test_pixel_shift_dir_close
        ? fx_z63_test_pixel_shift_dir_close(fd)
        : UINT32_C(0x80000001);
}
static uint32_t preferred_raw(void)
{
    return fx_z63_test_pixel_shift_preferred
        ? fx_z63_test_pixel_shift_preferred()
        : UINT32_MAX;
}
#endif

#if !defined(__aarch64__)
__attribute__((weak)) int32_t fx_z63_journal_native_open(const char *path,
                                                         uint32_t flags,
                                                         uint32_t attributes)
{
    (void)path;
    (void)flags;
    (void)attributes;
    return -1;
}
__attribute__((weak)) uint32_t fx_z63_journal_native_write(int32_t fd,
                                                           const void *bytes,
                                                           uint32_t length,
                                                           uint32_t *done,
                                                           void *ctx)
{
    (void)fd;
    (void)bytes;
    (void)length;
    (void)ctx;
    if (done)
        *done = 0u;
    return UINT32_C(0x80000001);
}
__attribute__((weak)) uint32_t fx_z63_journal_native_remove(const char *path)
{
    (void)path;
    return UINT32_C(0x80000001);
}
__attribute__((weak)) uint32_t fx_z63_pixel_card_rename(const char *from,
                                                         const char *to)
{
    (void)from;
    (void)to;
    return UINT32_C(0x80000001);
}
__attribute__((weak)) int32_t fx_card_boot_open(void *context, const char *path,
                                                uint32_t mode)
{
    (void)context;
    (void)path;
    (void)mode;
    return -1;
}
__attribute__((weak)) uint32_t fx_card_boot_close(void *context, int32_t fd)
{
    (void)context;
    (void)fd;
    return UINT32_C(0x80000001);
}
#endif

static int take(FxZ63PixelShiftService *service)
{
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&service->lock, 1u, memory_order_acquire)) {
        if (++tries >= 200000u)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}

static void give(FxZ63PixelShiftService *service)
{
    atomic_store_explicit(&service->lock, 0u, memory_order_release);
}

static void scan_close_all(FxZ63PixelShiftService *service)
{
    while (service->scan_stack) {
        --service->scan_stack;
        int32_t fd = service->scan_fd[service->scan_stack];
        service->scan_fd[service->scan_stack] = -1;
        if (fd >= 0)
            (void)dir_close(fd);
    }
}

static void scan_reset(FxZ63PixelShiftService *service)
{
    scan_close_all(service);
    service->scan_active = 0u;
    service->scan_done = 0u;
    service->scan_count = 0u;
    for (uint32_t i = 0u; i < FX_Z63_PIXEL_SCAN_STACK; ++i) {
        service->scan_fd[i] = -1;
        service->scan_path[i][0] = 0;
    }
}

void fx_z63_pixel_shift_service_init(FxZ63PixelShiftService *service)
{
    if (!service)
        return;
    memset(service, 0, sizeof(*service));
    atomic_init(&service->lock, 0u);
    atomic_init(&service->state, FX_Z63_PIXEL_SHIFT_IDLE);
    atomic_init(&service->last_result, FX_OK);
    atomic_init(&service->progress_staged, 0u);
    atomic_init(&service->progress_total, 0u);
    atomic_init(&service->completion_sequence, 0u);
    atomic_init(&service->cancel, 0u);
    for (uint32_t i = 0u; i < FX_Z63_PIXEL_SCAN_STACK; ++i)
        service->scan_fd[i] = -1;
}

static void fill_status(const FxZ63PixelShiftService *service,
                        FxZ63PixelShiftStatus *status)
{
    uint32_t state = atomic_load_explicit(&service->state, memory_order_acquire);
    memset(status, 0, sizeof(*status));
    status->busy = state == FX_Z63_PIXEL_SHIFT_RUNNING ? 1u : 0u;
    status->merge_state = state;
    status->last_result = atomic_load_explicit(&service->last_result,
                                               memory_order_acquire);
    status->progress_staged = atomic_load_explicit(&service->progress_staged,
                                                   memory_order_acquire);
    status->progress_total = atomic_load_explicit(&service->progress_total,
                                                  memory_order_acquire);
    status->completion_sequence = atomic_load_explicit(
        &service->completion_sequence, memory_order_acquire);
    status->runner_present = service->runner ? 1u : 0u;
    status->scan_active = service->scan_active ? 1u : 0u;
}

static void reply_status(const FxZ63PixelShiftService *service,
                         FxServiceReply *reply)
{
    FxZ63PixelShiftStatus status;
    fill_status(service, &status);
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
}

void fx_z63_pixel_shift_hook_reset(struct FxZ63PortState *port)
{
    if (!port)
        return;
    FxZ63PixelShiftService *service = &port->pixel_shift.service;
    if (!take(service)) {
        atomic_store_explicit(&service->cancel, 1u, memory_order_release);
        return;
    }
    atomic_store_explicit(&service->cancel, 1u, memory_order_release);
    atomic_store_explicit(&service->state, FX_Z63_PIXEL_SHIFT_IDLE,
                          memory_order_release);
    atomic_store_explicit(&service->last_result, FX_INTERRUPTED,
                          memory_order_release);
    atomic_store_explicit(&service->progress_staged, 0u, memory_order_release);
    atomic_store_explicit(&service->progress_total, 0u, memory_order_release);
    scan_reset(service);
    service->scan_done = 1u;
    service->select_count = 0u;
    service->runner = 0;
    service->runner_ctx = 0;
    give(service);
}

void fx_z63_pixel_shift_set_runner(struct FxZ63PortState *port,
                                   FxZ63PixelShiftRunner runner, void *ctx)
{
    if (!port)
        return;
    FxZ63PixelShiftService *service = &port->pixel_shift.service;
    if (!take(service))
        return;
    service->runner = runner;
    service->runner_ctx = ctx;
    give(service);
}

void fx_z63_pixel_shift_progress(struct FxZ63PortState *port,
                                 uint32_t staged, uint32_t total)
{
    if (!port)
        return;
    FxZ63PixelShiftService *service = &port->pixel_shift.service;
    atomic_store_explicit(&service->progress_staged, staged,
                          memory_order_release);
    atomic_store_explicit(&service->progress_total, total,
                          memory_order_release);
}

void fx_z63_pixel_shift_notify_complete(struct FxZ63PortState *port,
                                        uint32_t status)
{
    if (!port)
        return;
    FxZ63PixelShiftService *service = &port->pixel_shift.service;
    if (!take(service)) {
        atomic_store_explicit(&service->cancel, 1u, memory_order_release);
        return;
    }
    atomic_store_explicit(&service->cancel, 0u, memory_order_release);
    atomic_store_explicit(&service->state,
                          status == 0u ? FX_Z63_PIXEL_SHIFT_DONE
                                       : FX_Z63_PIXEL_SHIFT_FAILED,
                          memory_order_release);
    atomic_store_explicit(&service->last_result, status, memory_order_release);
    uint32_t sequence = atomic_load_explicit(&service->completion_sequence,
                                             memory_order_relaxed);
    atomic_store_explicit(&service->completion_sequence, sequence + 1u,
                          memory_order_release);
    give(service);
}

static uint32_t read_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static int text_len_bounded(const char *text, uint32_t capacity)
{
    for (uint32_t i = 0u; i < capacity; ++i)
        if (!text[i])
            return (int)i;
    return -1;
}

static int text_cmp(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return (int)(uint8_t)*left - (int)(uint8_t)*right;
}

static int lower_ascii(char ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

static int is_nef_name(const char *name)
{
    int length = text_len_bounded(name, FX_Z63_PIXEL_SHIFT_PATH_BYTES);
    if (length < 5)
        return 0;
    const char *tail = name + length - 4;
    return tail[0] == '.' && lower_ascii(tail[1]) == 'n' &&
           lower_ascii(tail[2]) == 'e' && lower_ascii(tail[3]) == 'f';
}

static int entry_name(const uint8_t *raw, char *out, uint32_t capacity)
{
    uint32_t limit = capacity - 1u;
    if (raw[14u] || raw[15u]) {
        for (uint32_t i = 0u; i < limit; ++i) {
            uint32_t ch = (uint32_t)raw[14u + 2u * i] |
                          (uint32_t)raw[15u + 2u * i] << 8;
            if (!ch) {
                out[i] = 0;
                return i != 0u;
            }
            if (ch > 127u)
                return 0;
            out[i] = (char)ch;
        }
        return 0;
    }
    for (uint32_t i = 0u; i < limit && i < 12u; ++i) {
        if (!raw[i]) {
            if (!i)
                return 0;
            out[i] = 0;
            return 1;
        }
        if (raw[i] > 127u)
            return 0;
        out[i] = (char)raw[i];
    }
    if (limit < 12u)
        return 0;
    out[12] = 0;
    return 1;
}

static int append_path(char *out, uint32_t capacity, const char *dir,
                       const char *name)
{
    int dlen = text_len_bounded(dir, capacity);
    uint32_t nlen = (uint32_t)text_len_bounded(name, FX_Z63_PIXEL_SHIFT_PATH_BYTES);
    if (dlen < 0 || nlen == UINT32_MAX ||
        (uint32_t)dlen + 1u + nlen + 1u > capacity)
        return 0;
    memcpy(out, dir, (size_t)dlen);
    out[dlen] = '\\';
    memcpy(out + dlen + 1, name, (size_t)nlen + 1u);
    return 1;
}

static FxResult scan_begin_locked(FxZ63PixelShiftService *service,
                                  FxServiceReply *reply)
{
    if (atomic_load_explicit(&service->state, memory_order_acquire) ==
        FX_Z63_PIXEL_SHIFT_RUNNING)
        return FX_BUSY;
    scan_reset(service);
    service->select_count = 0u;
    FxZ63PixelShiftScanBegin begin;
    memset(&begin, 0, sizeof(begin));
    begin.preferred_raw = preferred_raw();
    int32_t fd = -1;
    uint32_t status = dir_open("A:\\DCIM", &fd);
    if (status == 0u && fd >= 0) {
        service->scan_fd[0] = fd;
        service->scan_stack = 1u;
        memcpy(service->scan_path[0], "A:\\DCIM", sizeof("A:\\DCIM"));
        service->scan_active = 1u;
    } else if (status == FX_Z63_PIXEL_DIR_NOT_FOUND) {
        service->scan_done = 1u;
    } else {
        return FX_IO;
    }
    memcpy(reply->data, &begin, sizeof(begin));
    reply->bytes = (uint32_t)sizeof(begin);
    return FX_OK;
}

static FxResult scan_fail_locked(FxZ63PixelShiftService *service)
{
    scan_close_all(service);
    service->scan_active = 0u;
    service->scan_done = 1u;
    return FX_IO;
}

static void scan_entry_none(FxZ63PixelShiftService *service,
                            FxZ63PixelShiftScanEntry *entry)
{
    memset(entry, 0, sizeof(*entry));
    entry->done = service->scan_active ? 0u : 1u;
    entry->count = service->scan_count;
    entry->index = UINT32_MAX;
}

static FxResult scan_next_locked(FxZ63PixelShiftService *service,
                                 uint32_t max_entries,
                                 FxServiceReply *reply)
{
    if (atomic_load_explicit(&service->state, memory_order_acquire) ==
        FX_Z63_PIXEL_SHIFT_RUNNING)
        return FX_BUSY;
    FxZ63PixelShiftScanEntry entry;
    scan_entry_none(service, &entry);
    if (!service->scan_active) {
        memcpy(reply->data, &entry, sizeof(entry));
        reply->bytes = (uint32_t)sizeof(entry);
        return FX_OK;
    }
    uint8_t raw[FX_Z63_PIXEL_RAW_BYTES] __attribute__((aligned(8)));
    uint32_t inspected = 0u;
    while (inspected < max_entries && service->scan_active) {
        if (!service->scan_stack) {
            service->scan_active = 0u;
            service->scan_done = 1u;
            break;
        }
        uint32_t current = service->scan_stack - 1u;
        memset(raw, 0, sizeof(raw));
        uint32_t status = dir_next(service->scan_fd[current], raw);
        ++inspected;
        if (status == FX_Z63_PIXEL_DIR_END) {
            int32_t fd = service->scan_fd[current];
            service->scan_fd[current] = -1;
            --service->scan_stack;
            (void)dir_close(fd);
            continue;
        }
        if (status)
            return scan_fail_locked(service);
        char name[64];
        if (!entry_name(raw, name, (uint32_t)sizeof(name)) ||
            text_cmp(name, ".") == 0 || text_cmp(name, "..") == 0)
            continue;
        uint8_t attributes = raw[0x20e];
        if ((attributes & 0x10u) != 0u) {
            if (service->scan_stack >= FX_Z63_PIXEL_SCAN_STACK)
                continue;
            char child[FX_Z63_PIXEL_SHIFT_PATH_BYTES];
            if (!append_path(child, (uint32_t)sizeof(child),
                             service->scan_path[current], name))
                return scan_fail_locked(service);
            int32_t child_fd = -1;
            status = dir_open(child, &child_fd);
            if (status == FX_Z63_PIXEL_DIR_NOT_FOUND)
                continue;
            if (status != 0u || child_fd < 0)
                return scan_fail_locked(service);
            uint32_t next = service->scan_stack;
            service->scan_fd[next] = child_fd;
            memcpy(service->scan_path[next], child,
                   (size_t)text_len_bounded(child,
                       FX_Z63_PIXEL_SHIFT_PATH_BYTES) + 1u);
            service->scan_stack = next + 1u;
            continue;
        }
        if (!is_nef_name(name))
            continue;
        if (service->scan_count >= FX_Z63_PIXEL_SHIFT_MAX_FRAMES) {
            scan_close_all(service);
            service->scan_active = 0u;
            service->scan_done = 1u;
            break;
        }
        uint32_t index = service->scan_count;
        FxZ63PixelShiftFrame *frame = &service->frames[index];
        if (!append_path(frame->path, (uint32_t)sizeof(frame->path),
                         service->scan_path[current], name))
            return scan_fail_locked(service);
        frame->bytes = (uint64_t)read_u32(raw + 0x218) |
                       (uint64_t)read_u32(raw + 0x21c) << 32;
        service->scan_count = index + 1u;
        memset(&entry, 0, sizeof(entry));
        entry.bytes_low = read_u32(raw + 0x218);
        entry.bytes_high = read_u32(raw + 0x21c);
        entry.has_entry = 1u;
        entry.index = index;
        entry.count = service->scan_count;
        memcpy(entry.path, frame->path,
               (size_t)text_len_bounded(frame->path,
                   FX_Z63_PIXEL_SHIFT_PATH_BYTES) + 1u);
        if (service->scan_count >= FX_Z63_PIXEL_SHIFT_MAX_FRAMES) {
            scan_close_all(service);
            service->scan_active = 0u;
            service->scan_done = 1u;
        }
        entry.done = service->scan_active ? 0u : 1u;
        break;
    }
    if (!entry.has_entry) {
        entry.done = service->scan_active ? 0u : 1u;
        entry.count = service->scan_count;
        entry.index = UINT32_MAX;
    }
    memcpy(reply->data, &entry, sizeof(entry));
    reply->bytes = (uint32_t)sizeof(entry);
    return FX_OK;
}

static FxResult select_locked(FxZ63PixelShiftService *service,
                              const FxZ63PixelShiftSelection *selection)
{
    if (atomic_load_explicit(&service->state, memory_order_acquire) ==
        FX_Z63_PIXEL_SHIFT_RUNNING || service->scan_active)
        return FX_BUSY;
    if (selection->count > FX_Z63_PIXEL_SHIFT_MAX_FRAMES ||
        selection->count > service->scan_count)
        return FX_ARGUMENT;
    uint32_t seen = 0u;
    for (uint32_t i = 0u; i < selection->count; ++i) {
        uint32_t index = selection->scan_index[i];
        if (index >= service->scan_count)
            return FX_ARGUMENT;
        uint32_t bit = UINT32_C(1) << index;
        if (seen & bit)
            return FX_ARGUMENT;
        seen |= bit;
    }
    service->select_count = selection->count;
    for (uint32_t i = 0u; i < selection->count; ++i)
        service->select_index[i] = selection->scan_index[i];
    return FX_OK;
}

static void complete_locked(FxZ63PixelShiftService *service, uint32_t state,
                            uint32_t result)
{
    atomic_store_explicit(&service->state, state, memory_order_release);
    atomic_store_explicit(&service->last_result, result, memory_order_release);
    uint32_t sequence = atomic_load_explicit(&service->completion_sequence,
                                             memory_order_relaxed);
    atomic_store_explicit(&service->completion_sequence, sequence + 1u,
                          memory_order_release);
}

static FxResult run_locked(FxZ63PixelShiftService *service,
                           FxServiceReply *reply)
{
    uint32_t state = atomic_load_explicit(&service->state, memory_order_acquire);
    if (state == FX_Z63_PIXEL_SHIFT_RUNNING)
        return FX_BUSY;
    if (!service->select_count)
        return FX_STATE;
    if (!service->runner)
        return FX_CAPABILITY;
    atomic_store_explicit(&service->cancel, 0u, memory_order_release);
    atomic_store_explicit(&service->state, FX_Z63_PIXEL_SHIFT_RUNNING,
                          memory_order_release);
    atomic_store_explicit(&service->last_result, FX_OK, memory_order_release);
    atomic_store_explicit(&service->progress_staged, 0u, memory_order_release);
    atomic_store_explicit(&service->progress_total, 0u, memory_order_release);
    reply_status(service, reply);
    return FX_OK;
}

static FxResult step_locked(FxZ63PortState *port,
                            FxZ63PixelShiftService *service,
                            FxServiceReply *reply)
{
    uint32_t state = atomic_load_explicit(&service->state, memory_order_acquire);
    if (state != FX_Z63_PIXEL_SHIFT_RUNNING)
        return FX_STATE;
    if (atomic_load_explicit(&service->cancel, memory_order_acquire)) {
        complete_locked(service, FX_Z63_PIXEL_SHIFT_CANCELLED, FX_INTERRUPTED);
        reply_status(service, reply);
        return FX_OK;
    }
    int result = service->runner(port, service->runner_ctx,
                                 FX_Z63_PIXEL_SHIFT_STEP_PIXELS);
    if (result == FX_BUSY) {
        reply_status(service, reply);
        return FX_OK;
    }
    if (result == FX_OK) {
        complete_locked(service, FX_Z63_PIXEL_SHIFT_DONE, FX_OK);
    } else if (result == FX_INTERRUPTED) {
        complete_locked(service, FX_Z63_PIXEL_SHIFT_CANCELLED, FX_INTERRUPTED);
    } else {
        complete_locked(service, FX_Z63_PIXEL_SHIFT_FAILED, (uint32_t)result);
    }
    reply_status(service, reply);
    return FX_OK;
}

static FxResult cancel_locked(FxZ63PixelShiftService *service,
                              FxServiceReply *reply)
{
    if (atomic_load_explicit(&service->state, memory_order_acquire) ==
        FX_Z63_PIXEL_SHIFT_RUNNING) {
        atomic_store_explicit(&service->cancel, 1u, memory_order_release);
        complete_locked(service, FX_Z63_PIXEL_SHIFT_CANCELLED, FX_INTERRUPTED);
    }
    reply_status(service, reply);
    return FX_OK;
}

FxResult z63_svc_pixel_shift_call(FxZ63PortState *port,
                                  const FxServiceRequest *request,
                                  FxServiceReply *reply)
{
    if (!port || !request || !reply || request->arg[3] ||
        request->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    reply->bytes = 0u;
    FxZ63PixelShiftService *service = &port->pixel_shift.service;
    if (!take(service))
        return FX_BUSY;
    FxResult result = FX_ARGUMENT;
    uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_PIXEL_SHIFT_STATUS) {
        if (request->bytes) {
            result = FX_ARGUMENT;
        } else {
            reply_status(service, reply);
            result = FX_OK;
        }
    } else if (op == FX_Z63_PIXEL_SHIFT_SCAN_BEGIN) {
        result = request->bytes ? FX_ARGUMENT
                                : scan_begin_locked(service, reply);
    } else if (op == FX_Z63_PIXEL_SHIFT_SCAN_NEXT) {
        if (request->bytes != (uint32_t)sizeof(FxZ63PixelShiftScanNext)) {
            result = FX_ARGUMENT;
        } else {
            FxZ63PixelShiftScanNext next;
            memcpy(&next, request->data, sizeof(next));
            if (next.reserved || !next.max_entries || next.max_entries > 32u)
                result = FX_ARGUMENT;
            else
                result = scan_next_locked(service, next.max_entries, reply);
        }
    } else if (op == FX_Z63_PIXEL_SHIFT_SCAN_END) {
        if (request->bytes) {
            result = FX_ARGUMENT;
        } else {
            scan_close_all(service);
            service->scan_active = 0u;
            service->scan_done = 1u;
            result = FX_OK;
        }
    } else if (op == FX_Z63_PIXEL_SHIFT_SELECT) {
        if (request->bytes != (uint32_t)sizeof(FxZ63PixelShiftSelection)) {
            result = FX_ARGUMENT;
        } else {
            FxZ63PixelShiftSelection selection;
            memcpy(&selection, request->data, sizeof(selection));
            if (selection.reserved)
                result = FX_ARGUMENT;
            else
                result = select_locked(service, &selection);
        }
    } else if (op == FX_Z63_PIXEL_SHIFT_RUN) {
        result = request->bytes ? FX_ARGUMENT : run_locked(service, reply);
    } else if (op == FX_Z63_PIXEL_SHIFT_STEP) {
        result = request->bytes ? FX_ARGUMENT
                                : step_locked(port, service, reply);
    } else if (op == FX_Z63_PIXEL_SHIFT_CANCEL) {
        result = request->bytes ? FX_ARGUMENT
                                : cancel_locked(service, reply);
    }
    give(service);
    return result;
}

#if defined(__aarch64__)
static int card_open_write(void *ctx, const char *path)
{
    (void)ctx;
    return fx_z63_journal_native_open(path, 0x301u, 0u);
}

static int card_write(void *ctx, int fd, const uint8_t *bytes, uint32_t length)
{
    (void)ctx;
    uint32_t done = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, bytes, length, &done, 0);
    return rc == 0u && done == length ? 0 : -1;
}

static int card_close(void *ctx, int fd)
{
    (void)ctx;
    return fx_card_boot_close(0, fd) == 0u ? 0 : -1;
}

static int card_exists(void *ctx, const char *path)
{
    (void)ctx;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0)
        return 0;
    (void)fx_card_boot_close(0, fd);
    return 1;
}

static int card_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;
    return fx_z63_pixel_card_rename(from, to) == 0u ? 0 : -1;
}

static int card_remove(void *ctx, const char *path)
{
    (void)ctx;
    return fx_z63_journal_native_remove(path) == 0u ? 0 : -1;
}

const FxZ63PixelShiftFileOps *fx_z63_pixel_shift_card_ops(void)
{
    static const FxZ63PixelShiftFileOps ops = {
        0, card_open_write, card_write, card_close, card_exists,
        card_rename, card_remove
    };
    return &ops;
}
#else
const FxZ63PixelShiftFileOps *fx_z63_pixel_shift_card_ops(void)
{
    return 0;
}
#endif

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int pixel_shift_gate_ctrl(struct FxZ63PortState *port, uint32_t op)
{
    (void)op;
    fx_z63_pixel_shift_hook_reset(port);
    return 0;
}

Z63_GATE_REGISTER_FEATURE(pixel_shift_merge, {
    .id_code = Z63_FEATURE_PIXEL_SHIFT,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET,
    .control = pixel_shift_gate_ctrl,
});
