/* Z6III C2.01 sandboxed card FS I/O, 32 KiB aligned bulk FD bridge, and
 * streaming FS_DIGEST_FD (reuses Core fx_card_payload_crc32_step).
 * All mutations are jailed to <drive>:\FENESTRA\ with hard GATE.CFG / S_236BBD.*
 * write protection. */
#include "z63_debug_internal.h"
#include "../common/port_card_dma.h"
#include "fenestra_weak.h"
#include "fenestra_sha256.h"
#include "z63_c201_addrs.h"

extern int fx_z63_file_rel_allowed(const char *name, uint32_t name_bytes);

#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
FX_WEAK_DECL(int, fx_z63_test_raw_open, (const char *rel, uint32_t mode));
FX_WEAK_DECL(int, fx_z63_test_raw_seek, (int32_t fd, int64_t off, uint32_t whence, uint64_t *pos));
FX_WEAK_DECL(int, fx_z63_test_raw_read, (int32_t fd, uint8_t *out, uint32_t len, uint32_t *got));
FX_WEAK_DECL(int, fx_z63_test_raw_write, (int32_t fd, const uint8_t *in, uint32_t len, uint32_t *put));
FX_WEAK_DECL(int, fx_z63_test_raw_close, (int32_t fd));
FX_WEAK_DECL(int, fx_z63_test_raw_stat, (const char *rel, uint64_t *size));
FX_WEAK_DECL(int, fx_z63_test_raw_unlink, (const char *rel));
FX_WEAK_DECL(int, fx_z63_test_raw_rename, (const char *from, const char *to));
FX_WEAK_DECL(int, fx_z63_test_raw_mkdir, (const char *rel));
#endif

static uint32_t ascii_up(uint32_t c) { return (c >= 'a' && c <= 'z') ? c - 32u : c; }

static int ci_eq_c(const char *a, const char *b) {
    for (uint32_t i = 0u; i < 64u; ++i) {
        uint32_t ca = ascii_up((uint8_t)a[i]), cb = ascii_up((uint8_t)b[i]);
        if (ca != cb) return 0;
        if (!ca) return 1;
    }
    return 0;
}

#include "z63_debug_media.h"

/* Hard Port-side protection: GATE.CFG and S_236BBD.* are never mutated via raw FS syscalls.
 * Card-side updates under <drive>:\FENESTRA\ (including BOOT.BIN, PORTS/P_236BBD.BIN,
 * and BOOTPKG.BIN) are available when USB debug is enabled (independent of dev_mode)
 * so devtools can stage updates without flashing internal storage. */
static int rel_protected_for_write(const char *rel) {
    if (!rel || !rel[0]) return 1;
    if (ci_eq_c(rel, "GATE.CFG") || ci_eq_c(rel, "GATE.NEW")) return 1;
    if (ascii_up((uint8_t)rel[0]) == 'S' && rel[1] == '_' &&
        ascii_up((uint8_t)rel[2]) == '2' && ascii_up((uint8_t)rel[3]) == '3' &&
        ascii_up((uint8_t)rel[4]) == '6' && ascii_up((uint8_t)rel[5]) == 'B' &&
        ascii_up((uint8_t)rel[6]) == 'B' && ascii_up((uint8_t)rel[7]) == 'D' &&
        rel[8] == '.') return 1;
    return 0;
}

static uint32_t parse_rel_cstr(const uint8_t *p, uint32_t bytes,
                               char out[FX_Z63_DEBUG_FS_PATH_MAX], int allow_empty) {
    if (!bytes) {
        if (!allow_empty) return FX_Z63_DEBUG_ARGUMENT;
        out[0] = '\0';
        return FX_Z63_DEBUG_OK;
    }
    if (!p || bytes >= FX_Z63_DEBUG_FS_PATH_MAX) return FX_Z63_DEBUG_ARGUMENT;
    memcpy(out, p, bytes);
    out[bytes] = '\0';
    return fx_z63_file_rel_allowed(out, bytes + 1u) ? FX_Z63_DEBUG_OK : FX_Z63_DEBUG_DENIED;
}

#if (defined(__aarch64__) && defined(FX_FREESTANDING)) || defined(FX_PORT_SHIM_TEST)
static void build_path(char out[160], const char *rel) {
    static const char base[] = "A:\\FENESTRA\\";
    uint32_t pos = 0u;
    for (uint32_t i = 0u; i + 1u < sizeof(base) && pos + 1u < 160u; ++i)
        out[pos++] = base[i];
    out[0] = fx_port_active_drive();
    for (uint32_t i = 0u; rel && rel[i] && pos + 1u < 160u; ++i)
        out[pos++] = (rel[i] == '/') ? '\\' : rel[i];
    out[pos] = '\0';
}
#endif

#if defined(__aarch64__) && defined(FX_FREESTANDING)
void fx_z63_dbg_os_raw_close(int32_t fd) {
    (void)FX_PORT_CLOSE_FILE(fd);
}
static int os_raw_read(int32_t fd, uint8_t *out, uint32_t len, uint32_t *got) {
    return fx_port_card_read_bounced(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                                     fd, out, len, got) ? -1 : 0;
}
static int os_raw_read_aligned(int32_t fd, uint8_t *out_512, uint32_t len, uint32_t *got) {
    return fx_port_card_read_aligned(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                                     fd, out_512, len, got) ? -1 : 0;
}
static int os_raw_write(int32_t fd, const uint8_t *in, uint32_t len, uint32_t *put) {
    if (fx_port_media_removed()) return -1;
    fx_port_dma_clean_buf(in, len);
    return FX_PORT_FN(FX_PORT_CARD_WRITE,
        uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(fd, in, len, put, 0) ? -1 : 0;
}
static int os_raw_seek(const FxZ63DebugControlState *d, int32_t fd, int64_t off, uint32_t whence, uint64_t *pos) {
    if (!d || !d->seek64 || fx_port_media_removed()) return -1;
    /* Z6III C2.01 camera.card.seek64 returns 1 on success, 0 on failure. */
    return d->seek64(fd, off, whence, pos) ? 0 : -1;
}
#else
void fx_z63_dbg_os_raw_close(int32_t fd) {
    if (FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_close)) (void)fx_z63_test_raw_close(fd);
    else (void)fd;
}
static int os_raw_read(int32_t fd, uint8_t *out, uint32_t len, uint32_t *got) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_read) ? fx_z63_test_raw_read(fd, out, len, got) : -1;
}
static int os_raw_read_aligned(int32_t fd, uint8_t *out_512, uint32_t len, uint32_t *got) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_read) ? fx_z63_test_raw_read(fd, out_512, len, got) : -1;
}
static int os_raw_write(int32_t fd, const uint8_t *in, uint32_t len, uint32_t *put) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_write) ? fx_z63_test_raw_write(fd, in, len, put) : -1;
}
static int os_raw_seek(const FxZ63DebugControlState *d, int32_t fd, int64_t off, uint32_t whence, uint64_t *pos) {
    (void)d;
    return FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_seek) ? fx_z63_test_raw_seek(fd, off, whence, pos) : -1;
}
#endif

static uint32_t bulk_write_fd(FxPortState *s, FxZ63DebugControlState *d,
                              FxPtp *ptp, uint32_t slot, int32_t fd,
                              const FxZ63DebugBulkFd *b) {
    uint32_t g = fx_z63_dbg_mutation_gate(s);
    if (g != FX_Z63_DEBUG_OK) return g;
    if (d->raw_modes[slot] == FX_Z63_FS_MODE_READ) return FX_Z63_DEBUG_DENIED;
    if (!b->length || b->length > FX_Z63_DEBUG_FS_BULK_CHUNK_MAX) return FX_Z63_DEBUG_ARGUMENT;
    uint8_t *dst = dbg_bulk_data_ptr(d);
    if (!dst) return FX_Z63_DEBUG_NOT_READY;
    uint32_t copied = 0u;
    if (fx_ptp_copy_queued_body(ptp, b->generation, b->session, b->request_id,
                                (uint32_t)b->offset, dst, b->length, &copied) != FX_PTP_OK ||
        copied != b->length)
        return FX_Z63_DEBUG_INTEGRITY;
    uint32_t put = 0u;
    if (!fx_z63_dbg_io_active(s)) return FX_Z63_DEBUG_DENIED;
    if (os_raw_write(fd, dst, copied, &put) != 0 || put != copied)
        return FX_Z63_DEBUG_NOT_READY;
    return FX_Z63_DEBUG_OK;
}

static uint32_t bulk_read_fd_commit(FxPortState *s, FxZ63DebugControlState *d, FxPtp *ptp, int32_t fd,
                                    const FxZ63DebugBulkFd *b, uint32_t *ptp_rc_out) {
    if (b->length > FX_Z63_DEBUG_FS_BULK_CHUNK_MAX) return FX_Z63_DEBUG_ARGUMENT;
    uint8_t *data_dst = dbg_bulk_data_ptr(d);
    if (!data_dst) return FX_Z63_DEBUG_NOT_READY;
    uint32_t status = FX_Z63_DEBUG_OK, got = 0u;
    uint64_t pos = 0u, total = b->total_hint;
    if (!total && os_raw_seek(d, fd, 0, FX_Z63_SEEK_END, &total) != 0) {
        status = FX_Z63_DEBUG_NOT_READY;
    } else if (os_raw_seek(d, fd, (int64_t)b->offset, FX_Z63_SEEK_SET, &pos) != 0) {
        status = FX_Z63_DEBUG_NOT_READY;
    } else {
        if (!fx_z63_dbg_io_active(s)) return FX_Z63_DEBUG_DENIED;
        if (b->length && os_raw_read_aligned(fd, data_dst, b->length, &got) != 0)
            status = FX_Z63_DEBUG_NOT_READY;
    }
    return fx_z63_dbg_commit_read(s, ptp, b, data_dst, got, (uint32_t)total, status, ptp_rc_out);
}

uint32_t fx_z63_dbg_commit_read(FxPortState *s, FxPtp *ptp, const FxZ63DebugBulkFd *b,
                                uint8_t *data, uint32_t count, uint32_t total,
                                uint32_t status, uint32_t *ptp_rc_out) {
    uint8_t *body = data - 16u, *hdr = body - FX_Z63_DEBUG_HEADER;
    uint32_t out_data = 0u;
    if (status == FX_Z63_DEBUG_OK) {
        dbg_put32(body + 0, (uint32_t)b->offset);
        dbg_put32(body + 4, count);
        dbg_put32(body + 8, total);
        dbg_put32(body + 12, dbg_crc32_buf(data, count));
        out_data = 16u + count;
    }
    memset(hdr, 0, FX_Z63_DEBUG_HEADER);
    memcpy(hdr, "FDBR", 4u);
    dbg_put16(hdr + 4, (uint16_t)FX_Z63_DEBUG_PROTOCOL_VERSION);
    dbg_put16(hdr + 6, (uint16_t)b->status); /* FDBG opcode echoed by caller */
    dbg_put32(hdr + 8, b->echoed_id);
    dbg_put32(hdr + 12, status);
    dbg_put32(hdr + 16, out_data);
    dbg_put32(hdr + 20, 1u);
    if (!fx_z63_dbg_io_active(s)) return FX_Z63_DEBUG_DENIED;
    uint32_t rc = fx_ptp_commit_request(ptp, b->generation, b->session, b->request_id,
                                        hdr, FX_Z63_DEBUG_HEADER + out_data, FX_PTP_OK);
    if (ptp_rc_out) *ptp_rc_out = rc;
    return status;
}

uint32_t fx_z63_dbg_exec_bulk_fd(FxPortState *s, FxZ63DebugControlState *d,
                                 const FxZ63DebugBulkFd *b, uint32_t *ptp_rc_out) {
    if (ptp_rc_out) *ptp_rc_out = FX_PTP_OK;
    if (fx_port_media_removed()) return FX_Z63_DEBUG_NOT_READY;
    FxPtp *ptp = fx_port_core_ptp(s);
    if (!ptp || !b || !d->io_scratch || b->handle < 1u || b->handle > FX_Z63_DEBUG_FS_HANDLES)
        return FX_Z63_DEBUG_ARGUMENT;
    uint32_t slot = b->handle - 1u;
    int32_t fd = d->raw_fds[slot];
    if (fd < 0) return FX_Z63_DEBUG_STALE;
    if (d->media_files[slot] && (b->opcode != FX_Z63_DBG_IO_BULK_READ_FD_COMMIT ||
        !media_enabled(s))) return FX_Z63_DEBUG_DENIED;
    d->bulk_last_active_ms = fx_z63_dbg_now_ms();
    if (b->opcode == FX_Z63_DBG_IO_BULK_WRITE_FD)
        return bulk_write_fd(s, d, ptp, slot, fd, b);
    if (b->opcode == FX_Z63_DBG_IO_BULK_READ_FD_COMMIT)
        return bulk_read_fd_commit(s, d, ptp, fd, b, ptp_rc_out);
    return FX_Z63_DEBUG_UNSUPPORTED;
}

static uint32_t fs_stat(const FxZ63DebugControlState *d, const FxZ63DebugControlCall *c, uint8_t *out, uint32_t cap, uint32_t *ob) {
    char rel[FX_Z63_DEBUG_FS_PATH_MAX];
    uint32_t chk = parse_rel_cstr(c->payload, c->bytes, rel, 0);
    if (chk != FX_Z63_DEBUG_OK || cap < 16u) return chk != FX_Z63_DEBUG_OK ? chk : FX_Z63_DEBUG_ARGUMENT;
    if (!fx_z63_dbg_card_mounted()) return FX_Z63_DEBUG_NOT_READY;
    uint64_t sz = 0u;
    int rc = -1;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    char path[160]; build_path(path, rel);
    int32_t fd = fx_port_card_open(path, 0u, 0u);
    if (fd >= 0) {
        rc = os_raw_seek(d, fd, 0, FX_Z63_SEEK_END, &sz);
        fx_z63_dbg_os_raw_close(fd);
    }
#else
    (void)d;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_stat)) rc = fx_z63_test_raw_stat(rel, &sz);
#endif
    if (fx_port_media_removed()) return FX_Z63_DEBUG_NOT_READY;
    dbg_put64(out, rc == 0 ? sz : 0u);
    dbg_put32(out + 8, rc == 0 ? 1u : 0u);
    dbg_put32(out + 12, 0u);
    *ob = 16u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t fs_open(FxPortState *s, FxZ63DebugControlState *d,
                        const FxZ63DebugControlCall *c, uint8_t *out, uint32_t cap, uint32_t *ob) {
    char rel[FX_Z63_DEBUG_FS_PATH_MAX];
    uint32_t mode = c->arg0;
    int media = c->bytes && c->payload[0] == '/';
    uint32_t chk = media ? media_parse(s, c, rel, 0) : parse_rel_cstr(c->payload, c->bytes, rel, 0);
    if (chk != FX_Z63_DEBUG_OK || mode > FX_Z63_FS_MODE_APPEND || cap < 4u)
        return chk != FX_Z63_DEBUG_OK ? chk : FX_Z63_DEBUG_ARGUMENT;
    if (!fx_z63_dbg_card_mounted()) return FX_Z63_DEBUG_NOT_READY;
    if (mode != FX_Z63_FS_MODE_READ) {
        uint32_t g = fx_z63_dbg_mutation_gate(s);
        if (g != FX_Z63_DEBUG_OK) return g;
        if (rel_protected_for_write(rel)) return FX_Z63_DEBUG_DENIED;
    }
    uint32_t slot = FX_Z63_DEBUG_FS_HANDLES;
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_FS_HANDLES; ++i)
        if (d->raw_fds[i] < 0) { slot = i; break; }
    if (slot == FX_Z63_DEBUG_FS_HANDLES) return FX_Z63_DEBUG_BUSY;
    int32_t fd = -1;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    char path[160];
    if (media) media_path(path, rel);
    else build_path(path, rel);
    if (mode == FX_Z63_FS_MODE_READ) fd = fx_port_card_open(path, 0u, 0u);
    else if (mode == FX_Z63_FS_MODE_CREATE) { (void)fx_port_card_unlink(path); fd = fx_port_card_open(path, DBG_OPEN_CREATE, 0u); }
    else if (mode == FX_Z63_FS_MODE_WRITE) fd = fx_port_card_open(path, DBG_OPEN_WRITE, 0u);
    else { fd = fx_port_card_open(path, DBG_OPEN_WRITE, 0u); if (fd < 0) fd = fx_port_card_open(path, DBG_OPEN_CREATE, 0u); }
    if (fd >= 0 && mode == FX_Z63_FS_MODE_APPEND) { uint64_t end = 0u; (void)os_raw_seek(d, fd, 0, FX_Z63_SEEK_END, &end); }
#else
    if (FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_open)) fd = fx_z63_test_raw_open(rel, mode);
#endif
    if (fx_port_media_removed()) return FX_Z63_DEBUG_NOT_READY;
    if (fd < 0) return FX_Z63_DEBUG_NOT_FOUND;
    d->raw_fds[slot] = fd;
    d->raw_modes[slot] = (uint8_t)mode;
    d->media_files[slot] = (uint8_t)media;
    dbg_put32(out, slot + 1u);
    *ob = 4u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t fs_digest_fd(FxPortState *s, FxZ63DebugControlState *d, const FxZ63DebugControlCall *c,
                             uint8_t *out, uint32_t cap, uint32_t *ob) {
    uint32_t h = c->arg0;
    if (h < 1u || h > FX_Z63_DEBUG_FS_HANDLES || cap < 48u) return FX_Z63_DEBUG_ARGUMENT;
    int32_t fd = d->raw_fds[h - 1u];
    if (fd < 0) return FX_Z63_DEBUG_STALE;
    uint64_t pos = 0u;
    if (os_raw_seek(d, fd, 0, FX_Z63_SEEK_SET, &pos) != 0) return FX_Z63_DEBUG_NOT_READY;
    uint8_t *scratch = dbg_bulk_data_ptr(d);
    uint32_t chunk_cap = scratch ? FX_Z63_DEBUG_FS_BULK_CHUNK_MAX : 2048u;
    uint8_t fallback[2048] __attribute__((aligned(512)));
    uint8_t *buf = scratch ? scratch : fallback;
    FxSha256 sha;
    fx_sha256_init(&sha);
    uint32_t crc = UINT32_C(0xffffffff);
    uint64_t total = 0u;
    for (;;) {
        if (!fx_z63_dbg_io_active(s)) return FX_Z63_DEBUG_DENIED;
        uint32_t got = 0u;
        if (os_raw_read_aligned(fd, buf, chunk_cap, &got) != 0) return FX_Z63_DEBUG_NOT_READY;
        if (!got) break;
        crc = dbg_crc32_upd(crc, buf, got);
        if (fx_sha256_update(&sha, buf, got) != FX_OK) return FX_Z63_DEBUG_INTEGRITY;
        total += got;
        if (got < chunk_cap) break;
    }
    uint8_t digest[32];
    fx_sha256_final(&sha, digest);
    dbg_put64(out + 0, total);
    dbg_put32(out + 8, ~crc);
    dbg_put32(out + 12, 0u);
    memcpy(out + 16, digest, 32u);
    *ob = 48u;
    if (scratch) d->bulk_last_active_ms = fx_z63_dbg_now_ms();
    return FX_Z63_DEBUG_OK;
}

static uint32_t fs_unlink_mkdir(FxPortState *s, const FxZ63DebugControlCall *c) {
    uint32_t g = fx_z63_dbg_mutation_gate(s);
    if (g != FX_Z63_DEBUG_OK) return g;
    char rel[FX_Z63_DEBUG_FS_PATH_MAX];
    uint32_t chk = parse_rel_cstr(c->payload, c->bytes, rel, 0);
    if (chk != FX_Z63_DEBUG_OK) return chk;
    int is_unlink = (c->command == FX_Z63_DBG_IO_FS_UNLINK);
    if (is_unlink && rel_protected_for_write(rel)) return FX_Z63_DEBUG_DENIED;
    int rc = -1;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    char path[160]; build_path(path, rel);
    if (is_unlink) rc = fx_port_card_unlink(path) ? -1 : 0;
    else {
        int32_t dfd = -1;
        if (!fx_port_card_dir_open(path, &dfd) && dfd >= 0) {
            rc = fx_port_card_dir_close(dfd) ? -1 : 0;
        } else if (!fx_port_media_removed()) {
            rc = FX_PORT_FN(Z63_C201_CARD_MKDIR_FN, uint32_t (*)(const char *))(path) ? -1 : 0;
        }
    }
#else
    if (is_unlink && FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_unlink))
        rc = fx_z63_test_raw_unlink(rel);
    else if (!is_unlink && FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_mkdir))
        rc = fx_z63_test_raw_mkdir(rel);
#endif
    return rc == 0 ? FX_Z63_DEBUG_OK : FX_Z63_DEBUG_NOT_READY;
}

static uint32_t fs_rename(FxPortState *s, const FxZ63DebugControlCall *c) {
    uint32_t g = fx_z63_dbg_mutation_gate(s);
    if (g != FX_Z63_DEBUG_OK) return g;
    uint32_t l1 = c->arg0, n = c->bytes;
    if (!l1 || l1 >= n || l1 >= FX_Z63_DEBUG_FS_PATH_MAX || (n - l1) >= FX_Z63_DEBUG_FS_PATH_MAX)
        return FX_Z63_DEBUG_ARGUMENT;
    char from[FX_Z63_DEBUG_FS_PATH_MAX], to[FX_Z63_DEBUG_FS_PATH_MAX];
    if (parse_rel_cstr(c->payload, l1, from, 0) != FX_Z63_DEBUG_OK ||
        parse_rel_cstr(c->payload + l1, n - l1, to, 0) != FX_Z63_DEBUG_OK)
        return FX_Z63_DEBUG_DENIED;
    if (rel_protected_for_write(from) || rel_protected_for_write(to)) return FX_Z63_DEBUG_DENIED;
    int rc = -1;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    char p1[160], p2[160]; build_path(p1, from); build_path(p2, to);
    rc = fx_port_card_rename(p1, p2) ? -1 : 0;
#else
    if (FX_WEAK_HOOK_PRESENT(fx_z63_test_raw_rename)) rc = fx_z63_test_raw_rename(from, to);
#endif
    return rc == 0 ? FX_Z63_DEBUG_OK : FX_Z63_DEBUG_NOT_READY;
}

static uint32_t fs_dir(FxPortState *s, FxZ63DebugControlState *d, const FxZ63DebugControlCall *c, uint8_t *out, uint32_t cap, uint32_t *ob) {
#if (defined(__aarch64__) && defined(FX_FREESTANDING)) || defined(FX_PORT_SHIM_TEST)
    if (c->bytes && c->payload[0] == '/') return media_dir(s, d, c, out, cap, ob);
    char dir[FX_Z63_DEBUG_FS_PATH_MAX];
    uint32_t chk = parse_rel_cstr(c->payload, c->bytes, dir, 1);
    if (chk != FX_Z63_DEBUG_OK) return chk;
    if (cap < 8u) return FX_Z63_DEBUG_ARGUMENT;
    uint32_t max_entries = (cap - 8u) / (uint32_t)sizeof(FxZ63DebugFsListEntry);
    if (!max_entries) return FX_Z63_DEBUG_ARGUMENT;
    if (max_entries > FX_Z63_DEBUG_RAW_DIR_PAGE) max_entries = FX_Z63_DEBUG_RAW_DIR_PAGE;
    if (!fx_z63_dbg_card_mounted()) return FX_Z63_DEBUG_NOT_READY;

    char path[160]; build_path(path, dir);
    uint32_t plen = 0u; while (path[plen]) ++plen;
    if (plen > 3u && path[plen - 1u] == '\\') path[plen - 1u] = '\0';
    int32_t dfd = -1;
    if (fx_port_card_dir_open(path, &dfd) || dfd < 0)
        return fx_port_media_removed() ? FX_Z63_DEBUG_NOT_READY : FX_Z63_DEBUG_NOT_FOUND;

    FxZ63DebugRawDirPage page = {0};
    uint32_t result = FX_Z63_DEBUG_OK;
    for (uint32_t idx = 0u; idx < 256u; ++idx) {
        if (fx_port_media_removed() || !fx_z63_dbg_io_active(s)) {
            result = FX_Z63_DEBUG_NOT_READY;
            break;
        }
        uint8_t raw[0x220] __attribute__((aligned(8))) = {0};
        /* DevTools needs the on-card name, without the module catalog's .off translation. */
        uint32_t rc = FX_PORT_SHIM_RAW_DIR_NEXT(dfd, raw);
        if (rc == UINT32_C(0x80000030)) break;
        if (rc || fx_port_media_removed()) {
            result = FX_Z63_DEBUG_NOT_READY;
            break;
        }
        uint8_t attr = raw[0x20e];
        if (attr & 0x08u) continue;
        char name[FX_Z63_DEBUG_FS_MAX_NAME];
        fx_port_decode_module_dirent_name(raw, name, sizeof(name));
        if (!name[0] || (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])))) continue;
        if (page.total++ < c->arg0 || page.count == max_entries) continue;

        FxZ63DebugFsListEntry *entry = &page.entries[page.count++];
        dbg_copy_cstr(entry->name, sizeof(entry->name), name);
        entry->flags = (attr & 0x10u) ? 1u : 0u;
        if (!entry->flags) memcpy(&entry->size, raw + 0x218u, sizeof(entry->size));
    }
    if (fx_port_card_dir_close(dfd)) return FX_Z63_DEBUG_NOT_READY;
    if (result != FX_Z63_DEBUG_OK) return result;

    *ob = (uint32_t)(offsetof(FxZ63DebugRawDirPage, entries) + page.count * sizeof(page.entries[0]));
    memcpy(out, &page, *ob);
    return FX_Z63_DEBUG_OK;
#else
    (void)s; (void)d; (void)c; (void)out; (void)cap; (void)ob;
    return FX_Z63_DEBUG_NOT_READY;
#endif
}

static int media_handle_denied(FxPortState *s, const FxZ63DebugControlState *d,
                               const FxZ63DebugControlCall *c) {
    if (c->arg0 && c->arg0 <= FX_Z63_DEBUG_FS_HANDLES && d->media_files[c->arg0-1u]) {
        if (c->command == FX_Z63_DBG_IO_FS_WRITE || c->command == FX_Z63_DBG_IO_FS_DIGEST_FD)
            return 1;
        if ((c->command == FX_Z63_DBG_IO_FS_READ || c->command == FX_Z63_DBG_IO_FS_SEEK) &&
            !media_enabled(s)) return 1;
    }
    return 0;
}

uint32_t fx_z63_dbg_exec_fs_io(FxPortState *s, FxZ63DebugControlState *d,
                               const FxZ63DebugControlCall *c, uint8_t *out, uint32_t cap,
                               uint32_t *out_bytes) {
    *out_bytes = 0u;
    if (fx_port_media_removed() && c->command != FX_Z63_DBG_IO_FS_CLOSE) return FX_Z63_DEBUG_NOT_READY;
    if (media_handle_denied(s, d, c)) return FX_Z63_DEBUG_DENIED;
    switch (c->command) {
    case FX_Z63_DBG_IO_FS_STAT: return fs_stat(d, c, out, cap, out_bytes);
    case FX_Z63_DBG_IO_FS_OPEN: return fs_open(s, d, c, out, cap, out_bytes);
    case FX_Z63_DBG_IO_FS_SEEK: {
        uint32_t h = c->arg0, whence = c->arg1;
        if (h < 1u || h > FX_Z63_DEBUG_FS_HANDLES || whence > FX_Z63_SEEK_END || cap < 8u)
            return FX_Z63_DEBUG_ARGUMENT;
        int32_t fd = d->raw_fds[h - 1u];
        if (fd < 0) return FX_Z63_DEBUG_STALE;
        uint64_t pos = 0u;
        if (os_raw_seek(d, fd, (int64_t)c->address, whence, &pos) != 0) return FX_Z63_DEBUG_NOT_READY;
        dbg_put64(out, pos);
        *out_bytes = 8u;
        return FX_Z63_DEBUG_OK;
    }
    case FX_Z63_DBG_IO_FS_READ: {
        uint32_t h = c->arg0, len = c->arg1;
        if (h < 1u || h > FX_Z63_DEBUG_FS_HANDLES || !len || len > FX_Z63_DEBUG_RAW_IO_MAX || len > cap)
            return FX_Z63_DEBUG_ARGUMENT;
        int32_t fd = d->raw_fds[h - 1u];
        if (fd < 0) return FX_Z63_DEBUG_STALE;
        uint32_t got = 0u;
        if (os_raw_read(fd, out, len, &got) != 0) return FX_Z63_DEBUG_NOT_READY;
        *out_bytes = got;
        return FX_Z63_DEBUG_OK;
    }
    case FX_Z63_DBG_IO_FS_WRITE: {
        uint32_t h = c->arg0;
        if (h < 1u || h > FX_Z63_DEBUG_FS_HANDLES || !c->bytes || c->bytes > FX_Z63_DEBUG_RAW_IO_MAX || cap < 4u)
            return FX_Z63_DEBUG_ARGUMENT;
        uint32_t g = fx_z63_dbg_mutation_gate(s);
        if (g != FX_Z63_DEBUG_OK) return g;
        int32_t fd = d->raw_fds[h - 1u];
        if (fd < 0) return FX_Z63_DEBUG_STALE;
        if (d->raw_modes[h - 1u] == FX_Z63_FS_MODE_READ) return FX_Z63_DEBUG_DENIED;
        uint32_t put = 0u;
        if (os_raw_write(fd, c->payload, c->bytes, &put) != 0) return FX_Z63_DEBUG_NOT_READY;
        dbg_put32(out, put);
        *out_bytes = 4u;
        return FX_Z63_DEBUG_OK;
    }
    case FX_Z63_DBG_IO_FS_CLOSE:
        if (c->arg0 < 1u || c->arg0 > FX_Z63_DEBUG_FS_HANDLES) return FX_Z63_DEBUG_ARGUMENT;
        fx_z63_dbg_raw_close_one(d, c->arg0 - 1u);
        return fx_port_media_removed() ? FX_Z63_DEBUG_NOT_READY : FX_Z63_DEBUG_OK;
    case FX_Z63_DBG_IO_FS_DIGEST_FD: return fs_digest_fd(s, d, c, out, cap, out_bytes);
    case FX_Z63_DBG_IO_FS_UNLINK:
    case FX_Z63_DBG_IO_FS_MKDIR: return fs_unlink_mkdir(s, c);
    case FX_Z63_DBG_IO_FS_RENAME: return fs_rename(s, c);
    case FX_Z63_DBG_IO_FS_DIR: return fs_dir(s, d, c, out, cap, out_bytes);
    default: return FX_Z63_DEBUG_UNSUPPORTED;
    }
}
