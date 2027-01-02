/* Z6III C2.01 core plugin services: camera.plugin.callback v1,
 * camera.card.config v1, and z63.file v1. Zero .data/.bss. */
#include "z63_features.h"
#include "module_services/fn3_callback.h"
#include "module_services/core/power_status.h"
#include "module_services/port_abi/port_photo_enhance.h"
#include "../common/port_card_dma.h"
#include "fenestra_memory.h"
#include "fenestra_resources.h"

extern int fx_z63_app_ready(void);

int32_t fx_z63_plugin_card_open(const char *path, uint32_t flags, uint32_t attr) {
    if (!path || fx_port_media_removed() || !fx_z63_app_ready()) return -1;
    if (flags & 0x300u) {
        static const char dir[] = "FENESTRA\\";
        uint32_t i = 0u;
        if (path[0] && path[1] == ':' && path[2] == '\\') {
            for (; dir[i]; ++i) {
                char ch = path[3u + i];
                if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
                if (ch != dir[i]) break;
            }
        }
        if (power_status_refuses(dir[i] ? POWER_WRITE_FILE : POWER_WRITE_SETTINGS)) return -1;
    }
    return FX_PORT_SHIM_RAW_OPEN(path, flags, attr);
}

void fx_z63_core_svcs_init(FxZ63FeatureState *fs) {
    if (!fs) return;
    memset(fs->callbacks, 0, sizeof(fs->callbacks));
    memset(fs->files, 0, sizeof(fs->files));
    for (uint32_t i = 0u; i < Z63_FILE_SLOTS; ++i) fs->files[i].fd = -1;
}

int fx_z63_file_rel_allowed(const char *name, uint32_t name_bytes) {
    if (!name || !name_bytes) return 0;
    uint32_t len = 0u;
    while (len < name_bytes && name[len]) ++len;
    if (!len || name[0] == '\\' || name[0] == '/' || (len >= 2u && name[1] == ':'))
        return 0;
    for (uint32_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20u || c == 0x7fu || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|')
            return 0;
    }
    uint32_t seg = 0u;
    for (uint32_t i = 0u; i <= len; ++i) {
        if (i < len && name[i] != '\\' && name[i] != '/') continue;
        uint32_t seg_len = i - seg;
        if (!seg_len) return 0;
        if (seg_len == 1u && name[seg] == '.') return 0;
        if (seg_len == 2u && name[seg] == '.' && name[seg + 1u] == '.') return 0;
        seg = i + 1u;
    }
    return 1;
}

int fx_z63_fn3_callback_owned(const FxPlatformOwner *owner) {
    return fn3_callback_owned(owner);
}

/* Take a confirmation from a live stock-page list belonging to this
 * callback owner. Never hold the menu lock across settings or file I/O. */
FxResult fx_z63_fn3_choice(const FxPlatformOwner *owner, const FxServiceRequest *q,
                           uint32_t *slot, uint32_t *index) {
    static const uint16_t pages[] = {0x1e5u, 0x1eeu, 0x211u};
    static const char names[][7] = {"fn3.f2", "fn3.f3", "fn3.g2"};
    uint32_t handles[3];
    if (q->bytes != sizeof(handles)) return FX_ARGUMENT;
    memcpy(handles, q->data, sizeof(handles));
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs) return FX_STATE;
    FxZ63Menu2State *menu = &fs->menu2;
    if (atomic_exchange_explicit(&menu->lock, 1u, memory_order_acquire)) return FX_BUSY;
    FxResult rc = FX_EMPTY;
    for (uint32_t i = 0; i < 3; ++i) {
        if (!handles[i]) continue;
        if (handles[i] > Z63_MENU2_SLOTS) { rc = FX_ARGUMENT; break; }
        FxZ63Menu2Slot *row = &menu->slots[handles[i] - 1u];
        if (!row->in_use || row->owner != owner->owner || row->generation != owner->generation ||
            row->place != FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, pages[i]) ||
            row->control != FX_Z63_MENU2_CONTROL_LIST || memcmp(row->id, names[i], sizeof(names[i]))) {
            rc = FX_STALE;
            break;
        }
        if (!row->event_count) continue;
        /* Only the latest confirmed item on this row is relevant. */
        uint32_t last = (row->event_head + row->event_count - 1u) % Z63_MENU2_EVENTS;
        row->event_count = row->event_head = 0u;
        *slot = i;
        *index = row->events[last].value;
        rc = row->visible && row->enabled && row->list_labels && row->events[last].event == 1u &&
             *index < row->list_total ? FX_OK : FX_ARGUMENT;
        break;
    }
    atomic_store_explicit(&menu->lock, 0u, memory_order_release);
    return rc;
}

static FxZ63CallbackSlot *cb_slot(FxZ63FeatureState *fs, uint32_t feature) {
    return (fs && feature >= 1u && feature <= Z63_CALLBACK_SLOTS)
        ? &fs->callbacks[feature - 1u] : 0;
}

static int cb_owner_eq(const FxZ63CallbackSlot *sl, const FxPlatformOwner *owner) {
    return sl && owner &&
        atomic_load_explicit(&sl->owner, memory_order_acquire) == owner->owner &&
        atomic_load_explicit(&sl->generation, memory_order_acquire) == owner->generation;
}

static FxResult cb_attach(FxZ63FeatureState *fs, const FxPlatformOwner *owner,
                          const FxServiceRequest *q) {
    FxZ63CallbackFeature req;
    memcpy(&req, q->data, sizeof(req));
    FxZ63CallbackSlot *sl = cb_slot(fs, req.feature);
    if (!sl || req.reserved) return FX_ARGUMENT;
    int fn3 = req.feature == FX_Z63_CB_FN3;
    if (fn3 && (!owner || !owner->owner)) return FX_ARGUMENT;
    uint32_t zero = 0u;
    if (!atomic_compare_exchange_strong_explicit(&sl->attached, &zero, fn3 ? 2u : 1u,
            memory_order_acq_rel, memory_order_acquire))
        return zero == 1u && cb_owner_eq(sl, owner) ? FX_OK : FX_BUSY;
    if (fn3) fn3_new_attachment(sl);
    atomic_store_explicit(&sl->owner, owner ? owner->owner : 0u, memory_order_release);
    atomic_store_explicit(&sl->generation, owner ? owner->generation : 0u, memory_order_release);
    if (fn3) atomic_store_explicit(&sl->attached, 1u, memory_order_release);
    return FX_OK;
}

FxResult fx_z63_callback_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                  FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                  const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx; (void)b; (void)token;
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (op == FX_RESOURCE_ATTACH) { *cookie = 1u; return FX_OK; }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (fs && owner) {
            for (uint32_t i = 0u; i < Z63_CALLBACK_SLOTS; ++i)
                if (atomic_load_explicit(&fs->callbacks[i].attached, memory_order_acquire) &&
                    cb_owner_eq(&fs->callbacks[i], owner))
                    atomic_store_explicit(&fs->callbacks[i].attached, 0u, memory_order_release);
        }
        *cookie = 0u;
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL || !q || !a || !*cookie || !fs) return FX_STATE;
    uint32_t cmd = (uint32_t)q->arg[2];
    if (cmd == FX_Z63_CB_ATTACH && q->bytes == sizeof(FxZ63CallbackFeature))
        return cb_attach(fs, owner, q);
    if (cmd == FX_Z63_CB_DETACH && q->bytes == sizeof(FxZ63CallbackFeature)) {
        FxZ63CallbackFeature req;
        memcpy(&req, q->data, sizeof(req));
        FxZ63CallbackSlot *sl = cb_slot(fs, req.feature);
        if (!sl || req.reserved) return FX_ARGUMENT;
        if (cb_owner_eq(sl, owner))
            atomic_store_explicit(&sl->attached, 0u, memory_order_release);
        return FX_OK;
    }
    if (cmd == FX_Z63_CB_POLL && q->bytes == sizeof(FxZ63CallbackFeature)) {
        FxZ63CallbackFeature req;
        memcpy(&req, q->data, sizeof(req));
        FxZ63CallbackSlot *sl = cb_slot(fs, req.feature);
        if (!sl || req.reserved || !cb_owner_eq(sl, owner)) return FX_STALE;
        if (req.feature == FX_Z63_CB_FN3) {
            if (atomic_load(&sl->attached) != 1u) return FX_STALE;
            fn3_post_transition(fs, sl);
        }
        uint32_t rseq = atomic_load_explicit(&sl->req_seq, memory_order_acquire);
        uint32_t cseq = atomic_load_explicit(&sl->claimed_seq, memory_order_acquire);
        /* Callback ABI v1 uses sequence zero for a successful idle poll. */
        if (!rseq || rseq == cseq) {
            memset(a->value, 0, sizeof(a->value));
            return FX_OK;
        }
        atomic_store_explicit(&sl->claimed_seq, rseq, memory_order_release);
        a->value[0] = rseq;
        a->value[1] = atomic_load_explicit(&sl->req_kind, memory_order_acquire);
        a->value[2] = atomic_load_explicit(&sl->req_arg0, memory_order_acquire);
        a->value[3] = atomic_load_explicit(&sl->req_arg1, memory_order_acquire);
        return FX_OK;
    }
    if (cmd == FX_Z63_CB_ACK && q->bytes == sizeof(FxZ63CallbackAck)) {
        FxZ63CallbackAck req;
        memcpy(&req, q->data, sizeof(req));
        FxZ63CallbackSlot *sl = cb_slot(fs, req.feature);
        if (!sl || req.reserved || !cb_owner_eq(sl, owner)) return FX_STALE;
        if (req.feature == FX_Z63_CB_FN3 && !fn3_matching_ack(sl, req.sequence)) return FX_STALE;
        atomic_store_explicit(&sl->ack_result, (int32_t)req.result, memory_order_release);
        atomic_store_explicit(&sl->ack_seq, req.sequence, memory_order_release);
        return FX_OK;
    }
    return FX_ARGUMENT;
}

static int build_config_path(uint32_t path_kind, const FxPlatformOwner *owner, char out[FX_MODULE_ID_BYTES + 20u]) {
    static const char base[] = "A:\\FENESTRA\\";
    memcpy(out, base, sizeof(base));
    out[0] = fx_port_active_drive();
    uint32_t pos = (uint32_t)(sizeof(base) - 1u);
    if (path_kind == FX_Z63_CARD_CONFIG_PATH_LUT_CFG) {
        memcpy(out + pos, "LUT.CFG", 8u);
        return 1;
    }
    if (path_kind == FX_Z63_CARD_CONFIG_PATH_PLUGIN) {
        /* Owner numbers are loader slots. Never reuse a previous occupant's configuration. */
        const FxPortState *s = fx_port_state();
        if (!s || !owner || !owner->owner || owner->owner > FX_PORT_BOOT_ROWS) return 0;
        const char *id = s->boot_rows[owner->owner - 1u].id;
        out[pos++] = 'P'; out[pos++] = '_';
        uint32_t n = 0u;
        for (; n < FX_MODULE_ID_BYTES && id[n]; ++n) {
            char ch = id[n];
            if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
            if (!(ch >= 'A' && ch <= 'Z') && !(ch >= '0' && ch <= '9') && ch != '_' && ch != '-') return 0;
            out[pos++] = ch;
        }
        if (!n || n == FX_MODULE_ID_BYTES) return 0;
        memcpy(out + pos, ".CFG", 5u);
        return 1;
    }
    return 0;
}

static FxResult config_io(const char *path, uint32_t cmd, uint32_t size,
                          FxZ63CardConfigRecord rec, FxServiceReply *a);

FxResult fx_z63_card_config_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                     FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                     const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx; (void)b; (void)token;
    if (op == FX_RESOURCE_ATTACH) { *cookie = 1u; return FX_OK; }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) { *cookie = 0u; return FX_OK; }
    if (op != FX_RESOURCE_CALL || !q || !a || !*cookie) return FX_STATE;
    if (q->bytes != sizeof(FxZ63CardConfigRecord)) return FX_ARGUMENT;
    if (!fx_z63_app_ready() || fx_port_media_removed()) return FX_INTERRUPTED;
    FxZ63CardConfigRecord rec;
    memcpy(&rec, q->data, sizeof(rec));
    char path[FX_MODULE_ID_BYTES + 20u];
    if (!build_config_path(rec.path, owner, path)) return FX_ARGUMENT;
    return config_io(path, (uint32_t)q->arg[2], FX_Z63_CARD_CONFIG_RECORD_BYTES, rec, a);
}

/* Keep the legacy 16-byte file private to the photo service. */
FxResult fx_z63_photo_config_io(uint32_t cmd, FxZ63CardConfigRecord rec, FxServiceReply *a) {
    char path[] = "A:\\FENESTRA\\PHOTOENH.CFG";
    if (!fx_z63_app_ready() || fx_port_media_removed()) return FX_INTERRUPTED;
    path[0] = fx_port_active_drive();
    return config_io(path, cmd, FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES, rec, a);
}

static FxResult config_io(const char *path, uint32_t cmd, uint32_t size,
                          FxZ63CardConfigRecord rec, FxServiceReply *a) {
    if (cmd == FX_Z63_CARD_CONFIG_READ) {
        int32_t fd = fx_port_card_open(path, 0u, 0u);
        if (fx_port_media_removed()) return FX_INTERRUPTED;
        if (size == FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES && fd < 0 &&
            (uint32_t)fd != UINT32_C(0x80000010) && (uint32_t)fd != UINT32_C(0x80001001)) return FX_IO;
        if (fd < 0) return FX_EMPTY;
        uint32_t done = 0u;
        uint32_t rc = fx_port_card_read_bounced(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
            fd, rec.record, FX_Z63_CARD_CONFIG_RECORD_BYTES, &done);
        if (fx_port_media_removed()) return FX_INTERRUPTED;
        if (FX_PORT_CLOSE_FILE(fd) || rc) return FX_IO;
        rec.bytes = done;
        rec.step = 0u;
        rec.rc = rc;
        memcpy(a->data, &rec, sizeof(rec));
        a->bytes = (uint32_t)sizeof(rec);
        return FX_OK;
    }
    if (cmd == FX_Z63_CARD_CONFIG_WRITE) {
        if (rec.bytes != size || rec.step || rec.rc) return FX_ARGUMENT;
        if (power_status_refuses(POWER_WRITE_SETTINGS)) return FX_INTERRUPTED;
        int32_t fd = fx_port_card_open(path, 0x301u, 0u);
        if (fx_port_media_removed()) return FX_INTERRUPTED;
        if (fd < 0) return FX_IO;
        uint32_t done = 0u;
        fx_port_dma_clean_buf(rec.record, size);
        uint32_t wrc = FX_PORT_FN(FX_PORT_CARD_WRITE,
            uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(fd, rec.record, size, &done, 0);
        if (fx_port_media_removed()) return FX_INTERRUPTED;
        uint32_t crc = FX_PORT_CLOSE_FILE(fd);
        return (wrc || crc || done != size) ? FX_IO : FX_OK;
    }
    return FX_ARGUMENT;
}

/* used == 1 is a regular file. Directories carry a per-binding serial above 1. */
static FxResult file_close(FxZ63FileSlot *sl) {
    int32_t fd = sl->fd;
    sl->fd = -1;
    if (fd < 0) return FX_CLOSE;
    if (!fx_z63_app_ready() || fx_port_media_removed()) {
        sl->used = 0u;
        return FX_INTERRUPTED;
    }
    uint32_t rc = sl->used == 1u ? FX_PORT_CLOSE_FILE(fd) :
        FX_PORT_FN(FX_PORT_CARD_DIR_CLOSE, uint32_t (*)(int32_t))(fd);
    if (rc) return FX_CLOSE; /* Never retry or recycle an uncertain close. */
    sl->used = 0u;
    return FX_OK;
}

static FxResult file_dir_next(int32_t fd, FxServiceReply *a) {
    uint8_t raw[0x220] __attribute__((aligned(8))) = {0};
    /* Use the raw entry layout of card.files, without module catalog renaming. */
    uint32_t rc = FX_PORT_SHIM_RAW_DIR_NEXT(fd, raw);
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    if (rc) return rc == UINT32_C(0x80000030) ? FX_EMPTY : FX_IO;
    FxFileDirectoryEntry entry = {.attributes = raw[0x20e]};
    memcpy(&entry.bytes, raw + 0x218, sizeof(entry.bytes));
    memcpy(entry.name, raw + 14, 255u * sizeof(uint16_t));
    if (!entry.name[0]) {
        uint32_t i = 0u;
        while (i < 12u && raw[i] >= 0x20u && raw[i] < 0x7fu &&
               raw[i] != '/' && raw[i] != '\\') ++i;
        if (!raw[i]) for (uint32_t j = 0u; j < i; ++j) entry.name[j] = raw[j];
    }
    memcpy(a->data, &entry, sizeof(entry));
    a->bytes = sizeof(entry);
    return FX_OK;
}

static FxZ63FileSlot *file_by_handle(FxZ63FeatureState *fs, uint64_t handle, uint64_t token,
                                     int directory) {
    uint32_t slot = (uint32_t)handle, serial = (uint32_t)(handle >> 32);
    if (!slot || slot > Z63_FILE_SLOTS || (directory ? serial <= 1u : serial != 0u)) return 0;
    FxZ63FileSlot *sl = &fs->files[slot - 1u];
    if (sl->owner_token != token || sl->fd < 0 || sl->used != (directory ? serial : 1u)) return 0;
    return sl;
}

static FxResult file_open(FxZ63FeatureState *fs, uint64_t token, uint64_t *cookie,
                          uint32_t cmd, const FxServiceRequest *q, FxServiceReply *a) {
    FxFileRequest r = {0};
    if (cmd == FX_FILE_DIRECTORY_OPEN) {
        if (!q->bytes || q->bytes > sizeof(r.name)) return FX_ARGUMENT;
        memcpy(r.name, q->data, q->bytes);
    } else {
        if (q->bytes != sizeof(r)) return FX_ARGUMENT;
        memcpy(&r, q->data, sizeof(r));
        if (r.mode != FX_FILE_READ_ONLY) return FX_CAPABILITY;
    }
    uint32_t len = 0u;
    while (len < sizeof(r.name) && r.name[len]) ++len;
    if (len == sizeof(r.name) || (cmd == FX_FILE_DIRECTORY_OPEN && len + 1u != q->bytes) ||
        !fx_z63_file_rel_allowed(r.name, len + 1u)) return FX_ARGUMENT;
    int slot = -1;
    for (uint32_t i = 0u; i < Z63_FILE_SLOTS; ++i)
        if (!fs->files[i].used) { slot = (int)i; break; }
    if (slot < 0) return FX_BUDGET;
    char path[sizeof("A:/FENESTRA/") + sizeof(r.name)];
    static const char base[] = "A:\\FENESTRA\\";
    memcpy(path, base, sizeof(base));
    path[0] = fx_port_active_drive();
    uint32_t pos = (uint32_t)(sizeof(base) - 1u);
    for (uint32_t i = 0u; i < len; ++i)
        path[pos++] = (r.name[i] == '/') ? '\\' : r.name[i];
    path[pos] = '\0';
    int32_t fd = -1;
    uint32_t used = 1u;
    if (cmd == FX_FILE_DIRECTORY_OPEN) {
        if (*cookie >= UINT32_MAX) return FX_BUDGET;
        uint32_t rc = fx_port_card_dir_open(path, &fd);
        if (fx_port_media_removed()) return FX_INTERRUPTED;
        if (rc || fd < 0) return rc == UINT32_C(0x80000010) ? FX_EMPTY : FX_IO;
        used = (uint32_t)++*cookie;
    } else {
        fd = fx_port_card_open(path, 0u, 0u);
        if (fx_port_media_removed()) return FX_INTERRUPTED;
        if (fd < 0) return (uint32_t)fd == UINT32_C(0x80000010) ? FX_EMPTY : FX_IO;
    }
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    fs->files[slot] = (FxZ63FileSlot){.fd = fd, .owner_token = token, .used = used};
    a->value[0] = (uint32_t)slot + 1u;
    if (used > 1u) a->value[0] |= (uint64_t)used << 32;
    return FX_OK;
}

FxResult fx_z63_file_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx; (void)b; (void)owner;
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (op == FX_RESOURCE_ATTACH) {
        if (!fx_z63_app_ready() || fx_port_media_removed()) return FX_INTERRUPTED;
        *cookie = 1u;
        return FX_OK;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (fs) {
            for (uint32_t i = 0u; i < Z63_FILE_SLOTS; ++i)
                if (fs->files[i].used && fs->files[i].owner_token == token)
                    (void)file_close(&fs->files[i]);
        }
        *cookie = 0u;
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL || !q || !a || !*cookie || !fs) return FX_STATE;
    if (q->arg[2] > UINT32_MAX) return FX_ARGUMENT;
    uint32_t cmd = (uint32_t)q->arg[2];
    if (cmd != FX_FILE_CLOSE && cmd != FX_FILE_DIRECTORY_CLOSE &&
        (!fx_z63_app_ready() || fx_port_media_removed())) return FX_INTERRUPTED;
    if (cmd == FX_FILE_DIRECTORY_NEXT || cmd == FX_FILE_DIRECTORY_CLOSE) {
        if (q->bytes) return FX_ARGUMENT;
        FxZ63FileSlot *sl = file_by_handle(fs, q->arg[3], token, 1);
        if (!sl) return FX_STALE;
        return cmd == FX_FILE_DIRECTORY_CLOSE ? file_close(sl) : file_dir_next(sl->fd, a);
    }
    if (q->arg[3]) return FX_ARGUMENT;
    if (cmd == FX_FILE_DIRECTORY_OPEN || cmd == FX_FILE_OPEN)
        return file_open(fs, token, cookie, cmd, q, a);
    if ((cmd == FX_FILE_READ || cmd == FX_FILE_CLOSE) && q->bytes == sizeof(FxFileRequest)) {
        FxFileRequest r;
        memcpy(&r, q->data, sizeof(r));
        FxZ63FileSlot *sl = file_by_handle(fs, r.handle, token, 0);
        if (!sl) return FX_STALE;
        if (cmd == FX_FILE_CLOSE) return file_close(sl);
        if (!r.bytes || r.bytes > FX_SERVICE_BYTES) return FX_BOUNDS;
        uint32_t done = 0u;
        uint32_t rc = fx_port_card_read_bounced(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
            sl->fd, a->data, r.bytes, &done);
        if (fx_port_media_removed()) return FX_INTERRUPTED;
        if (rc) return FX_IO;
        if (done > r.bytes) return FX_INTEGRITY;
        a->bytes = done;
        return FX_OK;
    }
    return FX_ARGUMENT;
}
