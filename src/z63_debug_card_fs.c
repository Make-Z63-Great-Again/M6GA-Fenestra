#include "z63_debug_card_fs.h"
#include "fenestra_memory.h"
#include "fenestra_sha256.h"

#define FS_CHUNK FX_Z63_DEBUG_FS_CHUNK
#define FS_REL_CAP FX_Z63_DEBUG_FS_PATH_MAX
#define FX_Z63_DEBUG_FS_LIST_BUDGET_MS 8000u

extern uint8_t *fx_z63_debug_io_scratch(uint32_t *cap_out) __attribute__((weak));

static uint8_t *pick_io_buf(uint8_t fallback[FS_CHUNK], uint32_t *cap_out) {
    if (fx_z63_debug_io_scratch) {
        uint32_t cap = 0u;
        uint8_t *ext = fx_z63_debug_io_scratch(&cap);
        if (ext && cap >= FS_CHUNK) {
            *cap_out = cap;
            return ext;
        }
    }
    *cap_out = FS_CHUNK;
    return fallback;
}

typedef struct {
    FxSha256 sha;
    uint32_t crc;
    uint64_t bytes;
} FxCardDigest;

static uint32_t ascii_upper_u(uint32_t ch) {
    return (ch >= 'a' && ch <= 'z') ? ch - ('a' - 'A') : ch;
}

static int ci_equal_n(const char *a, const char *b, uint32_t length) {
    for (uint32_t i = 0u; i < length; ++i) {
        if (a[i] && ascii_upper_u((uint8_t)a[i]) != ascii_upper_u((uint8_t)b[i]))
            return 0;
        if (!a[i] || !b[i]) return a[i] == b[i];
    }
    return 1;
}

static uint32_t text_len(const char *s) {
    uint32_t n = 0u;
    if (s) while (s[n]) ++n;
    return n;
}

static int text_ends_with_ci(const char *s, uint32_t length, const char *suffix,
                             uint32_t suffix_len) {
    if (!s || length < suffix_len) return 0;
    return ci_equal_n(s + length - suffix_len, suffix, suffix_len);
}

static void digest_init(FxCardDigest *d) {
    fx_sha256_init(&d->sha);
    d->crc = UINT32_C(0xffffffff);
    d->bytes = 0u;
}

static void digest_update(FxCardDigest *d, const uint8_t *data, uint32_t length) {
    d->crc = fx_z63_debug_crc32_update(d->crc, data, length);
    (void)fx_sha256_update(&d->sha, data, length);
    d->bytes += length;
}

static void digest_final(const FxCardDigest *d, uint32_t *crc, uint8_t sha[32]) {
    if (crc) *crc = fx_z63_debug_crc32_final(d->crc);
    if (sha) fx_sha256_final(&d->sha, sha);
}

static void audit_text(const FxZ63CardFsIo *io, const char *op, const char *rel,
                       uint32_t result) {
    if (!io || !io->audit_append || !op) return;
    char line[128];
    uint32_t pos = 0u;
    uint32_t t = io->now_ms ? io->now_ms(io->ctx) : 0u;
    char digits[10];
    uint32_t n = 0u;
    do { digits[n++] = (char)('0' + (t % 10u)); t /= 10u; } while (t && n < sizeof(digits));
    while (n && pos + 1u < sizeof(line)) line[pos++] = digits[--n];
    const char *prefix = " op=";
    for (uint32_t i = 0u; prefix[i] && pos + 1u < sizeof(line); ++i) line[pos++] = prefix[i];
    for (uint32_t i = 0u; op[i] && pos + 1u < sizeof(line); ++i) line[pos++] = op[i];
    const char *mid = " path=";
    for (uint32_t i = 0u; mid[i] && pos + 1u < sizeof(line); ++i) line[pos++] = mid[i];
    for (uint32_t i = 0u; rel && rel[i] && pos + 1u < sizeof(line); ++i) line[pos++] = rel[i];
    const char *tail = " result=";
    for (uint32_t i = 0u; tail[i] && pos + 1u < sizeof(line); ++i) line[pos++] = tail[i];
    n = 0u;
    do { digits[n++] = (char)('0' + (result % 10u)); result /= 10u; } while (result && n < sizeof(digits));
    while (n && pos + 1u < sizeof(line)) line[pos++] = digits[--n];
    if (pos + 1u < sizeof(line)) line[pos++] = '\n';
    (void)io->audit_append(io->ctx, line, pos);
}

static uint32_t gate(const FxZ63CardFsIo *io) {
    if (!io) return FX_Z63_DEBUG_NOT_READY;
    return io->mutation_gate ? io->mutation_gate(io->ctx) : 0u;
}

static uint32_t make_tmp(const FxZ63CardFsIo *io, const char *rel, char out[FS_REL_CAP]) {
    static uint32_t nonce = 0u;
    const uint32_t n = text_len(rel);
    if (!rel || n >= FS_REL_CAP) return 0u;
    ++nonce;
    const uint32_t tag = ((io && io->now_ms ? io->now_ms(io->ctx) : 0u) ^ (nonce * 2654435761u));
    static const char hex[] = "0123456789ABCDEF";
    /* The stock open refuses double-extension / non-8.3 names (see
     * save_diag.h), so the upload temp keeps the target's directory but takes
     * a valid 8.3 basename: FX + 6 hex digits + single extension NEW. */
    uint32_t dir = n;
    while (dir && rel[dir - 1u] != '/') --dir;
    if (dir + 13u >= FS_REL_CAP) return 0u;
    memcpy(out, rel, dir);
    uint32_t pos = dir;
    out[pos++] = 'F';
    out[pos++] = 'X';
    for (uint32_t i = 0u; i < 6u; ++i)
        out[pos + i] = hex[(tag >> (20u - i * 4u)) & 0xfu];
    pos += 6u;
    memcpy(out + pos, ".NEW", 5u);
    pos += 4u;
    out[pos] = 0;
    return pos;
}

static uint32_t parent_dir(const char *rel, char out[16]) {
    uint32_t i = 0u;
    while (rel[i] && rel[i] != '/') ++i;
    if (!rel[i]) {
        out[0] = 0;
        return 0u;
    }
    if (i == 0u || i >= 16u) return UINT32_MAX;
    memcpy(out, rel, i);
    out[i] = 0;
    return i;
}

static uint32_t digest_file(const FxZ63CardFsIo *io, const char *rel,
                            FxZ63DebugFsStat *out, int include_sha) {
    if (!io || !io->read_at || !out) return FX_Z63_DEBUG_NOT_READY;
    uint8_t stack_chunk[FS_CHUNK];
    uint32_t chunk_cap = 0u;
    uint8_t *chunk = pick_io_buf(stack_chunk, &chunk_cap);
    FxCardDigest d;
    digest_init(&d);
    uint64_t offset = 0u;
    uint64_t total = 0u;
    for (;;) {
        uint32_t actual = 0u;
        const int rc = io->read_at(io->ctx, rel, offset, chunk, chunk_cap,
                                   &actual, &total);
        if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
        if (rc == 1) return FX_Z63_DEBUG_NOT_READY;
        if (actual > chunk_cap) return FX_Z63_DEBUG_INTEGRITY;
        if (!actual) break;
        digest_update(&d, chunk, actual);
        if (offset > UINT64_MAX - actual) return FX_Z63_DEBUG_BOUNDS;
        offset += actual;
        if (total && offset == total) break;
        if (total && offset > total) return FX_Z63_DEBUG_INTEGRITY;
    }
    memset(out, 0, sizeof(*out));
    out->size = d.bytes;
    out->exists = 1u;
    digest_final(&d, &out->crc32, include_sha ? out->sha256 : 0);
    return FX_Z63_DEBUG_OK;
}

static uint32_t verify_rel(const FxZ63CardFsIo *io, const char *rel, uint64_t expected_size,
                           uint32_t check_mode, uint32_t expected_crc,
                           const uint8_t expected_sha[32], FxZ63DebugFsStat *st) {
    FxZ63DebugFsStat got;
    const uint32_t rc = digest_file(io, rel, &got, 1);
    if (rc != FX_Z63_DEBUG_OK) return rc;
    if (got.size != expected_size) return FX_Z63_DEBUG_INTEGRITY;
    if ((check_mode & FX_Z63_DEBUG_FS_CHECK_CRC32) && got.crc32 != expected_crc)
        return FX_Z63_DEBUG_INTEGRITY;
    if ((check_mode & FX_Z63_DEBUG_FS_CHECK_SHA256) &&
        memcmp(got.sha256, expected_sha, 32u) != 0)
        return FX_Z63_DEBUG_INTEGRITY;
    if (st) *st = got;
    return FX_Z63_DEBUG_OK;
}

/* The stock open refuses long or double-extension names on exFAT, so backups
 * are 8.3: <8 hex>.BAK holds the bytes and <8 hex>.TXT holds the target path. */
static uint32_t encode_backup_base(uint32_t sequence, char out[16]) {
    static const char hex[] = "0123456789ABCDEF";
    if (!sequence) return 0u;
    for (uint32_t i = 0u; i < 8u; ++i)
        out[i] = hex[(sequence >> (28u - i * 4u)) & 0xfu];
    out[8u] = 0;
    return 8u;
}

static int parse_backup_name(const char *name, uint32_t length, uint32_t *sequence) {
    if (!name || length != 8u + 4u) return 0;
    if (!text_ends_with_ci(name, length, ".BAK", 4u)) return 0;
    uint32_t seq = 0u;
    for (uint32_t i = 0u; i < 8u; ++i) {
        const uint32_t ch = ascii_upper_u((uint8_t)name[i]);
        uint32_t digit;
        if (ch >= '0' && ch <= '9') digit = ch - '0';
        else if (ch >= 'A' && ch <= 'F') digit = ch - 'A' + 10u;
        else return 0;
        seq = (seq << 4u) | digit;
    }
    if (!seq) return 0;
    if (sequence) *sequence = seq;
    return 1;
}

static uint32_t backup_paths(uint32_t sequence, char data[16], char side[16]) {
    if (!encode_backup_base(sequence, data)) return 0u;
    memcpy(side, data, 9u);
    memcpy(side + 8u, ".TXT", 5u);
    return 1u;
}

/* Reads the target path recorded beside a backup; returns 0 when unreadable. */
static int read_backup_target(const FxZ63CardFsIo *io, uint32_t sequence,
                              char target[FX_Z63_DEBUG_FS_MAX_NAME], uint32_t *target_len) {
    char side[FS_REL_CAP];
    char base[16], tail[16];
    if (!io || !io->read_at || !backup_paths(sequence, base, tail)) return 0;
    memcpy(side, "BACKUP/", 7u);
    memcpy(side + 7u, tail, 13u);
    uint32_t actual = 0u;
    uint64_t total = 0u;
    const int rc = io->read_at(io->ctx, side, 0u, (uint8_t *)target,
                               FX_Z63_DEBUG_FS_MAX_NAME - 1u, &actual, &total);
    if (rc != 0 || actual == 0u || actual >= FX_Z63_DEBUG_FS_MAX_NAME || total != actual) return 0;
    target[actual] = 0;
    if (!fx_z63_debug_fs_valid_path(target, actual, 1)) return 0;
    if (target_len) *target_len = actual;
    return 1;
}

static uint32_t ensure_backup_dir(const FxZ63CardFsIo *io) {
    if (!io || !io->ensure_dir) return FX_Z63_DEBUG_UNSUPPORTED;
    return io->ensure_dir(io->ctx, "BACKUP") == 0 ? FX_Z63_DEBUG_OK : FX_Z63_DEBUG_NOT_READY;
}

static uint32_t max_backup_sequence(const FxZ63CardFsIo *io, uint32_t *max_seq) {
    if (!io || !io->list_dir) return FX_Z63_DEBUG_UNSUPPORTED;
    uint32_t best = 0u;
    for (uint32_t index = 0u; ; ++index) {
        char name[64];
        uint64_t size = 0u;
        uint32_t is_dir = 0u;
        const int rc = io->list_dir(io->ctx, "BACKUP", index, name, sizeof(name),
                                    &size, &is_dir);
        if (rc == 1) break;
        if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
        if (is_dir) continue;
        uint32_t seq = 0u;
        if (parse_backup_name(name, text_len(name), &seq)) {
            if (seq > best) best = seq;
        }
        if (index > 16384u) return FX_Z63_DEBUG_BOUNDS;
    }
    if (max_seq) *max_seq = best;
    return FX_Z63_DEBUG_OK;
}

static uint32_t total_known(const FxZ63CardFsIo *io, uint64_t *used) {
    if (!io || !used) return FX_Z63_DEBUG_ARGUMENT;
    *used = 0u;
    if (io->total_bytes_ex) return io->total_bytes_ex(io->ctx, used);
    const uint64_t total = io->total_bytes ? io->total_bytes(io->ctx) : 0u;
    if (total == UINT64_MAX) return FX_Z63_DEBUG_BUSY;
    *used = total;
    return FX_Z63_DEBUG_OK;
}

static uint32_t read_all_into_temp(const FxZ63CardFsIo *io, const char *src,
                                   const char *tmp, uint64_t expected_size,
                                   uint32_t *crc, uint8_t sha[32]);

static uint32_t backup_existing(const FxZ63CardFsIo *io, const char *rel,
                                uint32_t *out_sequence, char backup_out[FS_REL_CAP]) {
    if (!io || !io->stat || !io->read_at || !io->write_begin ||
        !io->write_chunk || !io->write_finish)
        return FX_Z63_DEBUG_UNSUPPORTED;
    uint64_t size = 0u;
    int rc = io->stat(io->ctx, rel, &size);
    if (rc == 1) return FX_Z63_DEBUG_OK; /* nothing to back up */
    if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
    const uint32_t dir_rc = ensure_backup_dir(io);
    if (dir_rc != FX_Z63_DEBUG_OK) return dir_rc;
    uint32_t max_seq = 0u;
    rc = (int)max_backup_sequence(io, &max_seq);
    if (rc != 0) return (uint32_t)rc;
    if (max_seq == UINT32_MAX) return FX_Z63_DEBUG_BOUNDS;
    uint64_t used = 0u;
    const uint32_t total_rc = total_known(io, &used);
    if (total_rc != FX_Z63_DEBUG_OK) return total_rc;
    if (size > UINT64_MAX - used)
        return FX_Z63_DEBUG_NO_SPACE;
    char backup[FS_REL_CAP];
    char base[16], tail[16];
    if (!backup_paths(max_seq + 1u, base, tail)) return FX_Z63_DEBUG_BOUNDS;
    memcpy(backup, "BACKUP/", 7u);
    memcpy(backup + 7u, base, 9u);
    memcpy(backup + 15u, ".BAK", 5u);
    uint32_t crc = 0u;
    uint8_t sha[32];
    uint32_t copy_rc = read_all_into_temp(io, rel, backup, size, &crc, sha);
    if (copy_rc != FX_Z63_DEBUG_OK) return copy_rc;
    copy_rc = verify_rel(io, backup, size,
                         FX_Z63_DEBUG_FS_CHECK_CRC32 | FX_Z63_DEBUG_FS_CHECK_SHA256,
                         crc, sha, 0);
    if (copy_rc != FX_Z63_DEBUG_OK) {
        if (io->remove_path) (void)io->remove_path(io->ctx, backup);
        return copy_rc;
    }
    /* Sidecar naming the target; without it the backup can never be found. */
    memcpy(backup + 15u, ".TXT", 5u);
    const uint32_t rel_len = text_len(rel);
    if (io->write_begin(io->ctx, backup, rel_len) != 0 ||
        io->write_chunk(io->ctx, (const uint8_t *)rel, rel_len) != 0 ||
        io->write_finish(io->ctx, backup) != 0) {
        if (io->abort_write) (void)io->abort_write(io->ctx, backup);
        memcpy(backup + 15u, ".BAK", 5u);
        if (io->remove_path) (void)io->remove_path(io->ctx, backup);
        return FX_Z63_DEBUG_NOT_READY;
    }
    memcpy(backup + 15u, ".BAK", 5u);
    audit_text(io, "backup", rel, 0u);
    if (out_sequence) *out_sequence = max_seq + 1u;
    if (backup_out) {
        const uint32_t n = text_len(backup);
        memcpy(backup_out, backup, n + 1u);
    }
    return FX_Z63_DEBUG_OK;
}

static uint32_t restore_backup_copy(const FxZ63CardFsIo *io, const char *backup,
                                    const char *rel) {
    if (!io || !backup || !rel || !io->stat || !io->read_at ||
        !io->write_begin || !io->write_chunk || !io->write_finish ||
        !io->rename_path || !io->remove_path)
        return FX_Z63_DEBUG_UNSUPPORTED;
    uint64_t size = 0u;
    if (io->stat(io->ctx, backup, &size) != 0)
        return FX_Z63_DEBUG_ROLLBACK_FAILED;
    char tmp[FS_REL_CAP];
    if (!make_tmp(io, rel, tmp)) return FX_Z63_DEBUG_ROLLBACK_FAILED;
    uint32_t crc = 0u;
    uint8_t sha[32];
    uint32_t rc = read_all_into_temp(io, backup, tmp, size, &crc, sha);
    if (rc != FX_Z63_DEBUG_OK) return FX_Z63_DEBUG_ROLLBACK_FAILED;
    rc = verify_rel(io, tmp, size,
                    FX_Z63_DEBUG_FS_CHECK_CRC32 | FX_Z63_DEBUG_FS_CHECK_SHA256,
                    crc, sha, 0);
    if (rc != FX_Z63_DEBUG_OK) {
        if (io->abort_write) (void)io->abort_write(io->ctx, tmp);
        return FX_Z63_DEBUG_ROLLBACK_FAILED;
    }
    if (io->stat(io->ctx, rel, 0) == 0 &&
        io->remove_path(io->ctx, rel) != 0) {
        if (io->abort_write) (void)io->abort_write(io->ctx, tmp);
        return FX_Z63_DEBUG_ROLLBACK_FAILED;
    }
    if (io->rename_path(io->ctx, tmp, rel) != 0) {
        if (io->abort_write) (void)io->abort_write(io->ctx, tmp);
        return FX_Z63_DEBUG_ROLLBACK_FAILED;
    }
    if (verify_rel(io, rel, size,
                   FX_Z63_DEBUG_FS_CHECK_CRC32 | FX_Z63_DEBUG_FS_CHECK_SHA256,
                   crc, sha, 0) != FX_Z63_DEBUG_OK)
        return FX_Z63_DEBUG_ROLLBACK_FAILED;
    return FX_Z63_DEBUG_OK;
}

static uint32_t install_temp(const FxZ63CardFsIo *io, const char *tmp, const char *rel,
                             uint64_t expected_size, uint32_t check_mode,
                             uint32_t expected_crc, const uint8_t expected_sha[32],
                             FxZ63DebugFsStat *stat_out) {
    char backup[FS_REL_CAP];
    backup[0] = 0;
    int existed = 0;
    if (io->stat && io->stat(io->ctx, rel, 0) == 0) existed = 1;
    if (existed) {
        if (!io->remove_path) return FX_Z63_DEBUG_UNSUPPORTED;
        const uint32_t backup_rc = backup_existing(io, rel, 0, backup);
        if (backup_rc != FX_Z63_DEBUG_OK) return backup_rc;
        if (io->remove_path(io->ctx, rel) != 0 ||
            io->stat(io->ctx, rel, 0) != 1)
            return FX_Z63_DEBUG_NOT_READY;
    }
    if (io->rename_path(io->ctx, tmp, rel) != 0) {
        if (existed && backup[0])
            (void)restore_backup_copy(io, backup, rel);
        return FX_Z63_DEBUG_NOT_READY;
    }
    const uint32_t verified = verify_rel(io, rel, expected_size, check_mode,
                                         expected_crc, expected_sha, stat_out);
    if (verified != FX_Z63_DEBUG_OK) {
        if (io->remove_path) (void)io->remove_path(io->ctx, rel);
        if (existed && backup[0]) {
            if (restore_backup_copy(io, backup, rel) != FX_Z63_DEBUG_OK)
                return FX_Z63_DEBUG_ROLLBACK_FAILED;
        }
        return verified;
    }
    return FX_Z63_DEBUG_OK;
}

static uint32_t read_all_into_temp(const FxZ63CardFsIo *io, const char *src,
                                   const char *tmp, uint64_t expected_size,
                                   uint32_t *crc, uint8_t sha[32]) {
    if (!io || !io->read_at || !io->write_begin || !io->write_chunk || !io->write_finish)
        return FX_Z63_DEBUG_UNSUPPORTED;
    if (io->write_begin(io->ctx, tmp, expected_size) != 0) return FX_Z63_DEBUG_NO_SPACE;
    uint8_t stack_chunk[FS_CHUNK];
    uint32_t chunk_cap = 0u;
    uint8_t *chunk = pick_io_buf(stack_chunk, &chunk_cap);
    FxCardDigest d;
    digest_init(&d);
    uint64_t offset = 0u;
    uint64_t total = 0u;
    uint32_t result = FX_Z63_DEBUG_OK;
    for (;;) {
        uint32_t actual = 0u;
        const int rc = io->read_at(io->ctx, src, offset, chunk, chunk_cap, &actual, &total);
        if (rc < 0 || rc == 1) {
            result = FX_Z63_DEBUG_NOT_READY;
            break;
        }
        if (actual > chunk_cap) {
            result = FX_Z63_DEBUG_INTEGRITY;
            break;
        }
        if (!actual) break;
        if (io->write_chunk(io->ctx, chunk, actual) != 0) {
            result = FX_Z63_DEBUG_NO_SPACE;
            break;
        }
        digest_update(&d, chunk, actual);
        offset += actual;
        if (offset > expected_size) {
            result = FX_Z63_DEBUG_INTEGRITY;
            break;
        }
        if (offset == total) break;
    }
    if (result == FX_Z63_DEBUG_OK) {
        if (offset != expected_size) result = FX_Z63_DEBUG_INTEGRITY;
        else if (io->write_finish(io->ctx, tmp) != 0) result = FX_Z63_DEBUG_NOT_READY;
    }
    if (result != FX_Z63_DEBUG_OK) {
        if (io->abort_write) (void)io->abort_write(io->ctx, tmp);
        return result;
    }
    digest_final(&d, crc, sha);
    return FX_Z63_DEBUG_OK;
}

static uint32_t install_replace_no_backup(const FxZ63CardFsIo *io, const char *tmp,
                                          const char *rel, uint64_t expected_size,
                                          uint32_t crc, const uint8_t sha[32],
                                          FxZ63DebugFsStat *stat_out) {
    char old[FS_REL_CAP];
    old[0] = 0;
    const int existed = io->stat && io->stat(io->ctx, rel, 0) == 0;
    if (existed) {
        if (!make_tmp(io, rel, old)) return FX_Z63_DEBUG_BOUNDS;
        if (io->rename_path(io->ctx, rel, old) != 0) return FX_Z63_DEBUG_NOT_READY;
    }
    if (io->rename_path(io->ctx, tmp, rel) != 0) {
        if (existed) (void)io->rename_path(io->ctx, old, rel);
        return FX_Z63_DEBUG_NOT_READY;
    }
    const uint32_t mode = FX_Z63_DEBUG_FS_CHECK_CRC32 | FX_Z63_DEBUG_FS_CHECK_SHA256;
    const uint32_t rc = verify_rel(io, rel, expected_size, mode, crc, sha, stat_out);
    if (rc != FX_Z63_DEBUG_OK) {
        if (io->remove_path) (void)io->remove_path(io->ctx, rel);
        if (existed) {
            if (io->rename_path(io->ctx, old, rel) != 0)
                return FX_Z63_DEBUG_ROLLBACK_FAILED;
        }
        return rc;
    }
    if (existed && io->remove_path) (void)io->remove_path(io->ctx, old);
    return FX_Z63_DEBUG_OK;
}

void fx_z63_cardfs_reset(FxZ63CardFs *fs) {
    if (fs) memset(fs, 0, sizeof(*fs));
}

uint32_t fx_z63_cardfs_stat(const FxZ63CardFsIo *io, const char *rel,
                            FxZ63DebugFsStat *out) {
    if (!io || !out || !rel) return FX_Z63_DEBUG_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!io->read_at) return FX_Z63_DEBUG_UNSUPPORTED;
    /* Single pass: avoid calling io->stat() first because native_stat scans
     * the whole file when the stock 64-bit seek ABI is unavailable. */
    uint8_t probe = 0u;
    uint32_t actual = 0u;
    uint64_t total = 0u;
    const uint32_t rc = digest_file(io, rel, out, 1);
    if (rc == FX_Z63_DEBUG_NOT_READY && io->stat) {
        int exists_rc = io->stat(io->ctx, rel, &total);
        if (exists_rc == 1) {
            memset(out, 0, sizeof(*out));
            return FX_Z63_DEBUG_OK;
        }
    } else if (rc == FX_Z63_DEBUG_NOT_READY) {
        (void)probe;
        (void)actual;
    }
    return rc;
}

uint32_t fx_z63_cardfs_read_chunk(const FxZ63CardFsIo *io, const char *rel,
                                  uint64_t offset, uint32_t length, uint8_t *out,
                                  uint32_t *actual, uint64_t *total) {
    if (!io || !io->read_at || !rel || !out || !actual || !total)
        return FX_Z63_DEBUG_ARGUMENT;
    *actual = 0u;
    *total = 0u;
    uint64_t size = 0u;
    int rc;
    if (io->stat) {
        rc = io->stat(io->ctx, rel, &size);
        if (rc == 1) return FX_Z63_DEBUG_NOT_READY;
        if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
    }
    rc = io->read_at(io->ctx, rel, offset, out, length, actual, &size);
    if (rc == 1) return FX_Z63_DEBUG_NOT_READY;
    if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
    *total = size;
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_cardfs_write_begin(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                                   const char *rel, uint64_t total) {
    if (!fs || !io || !rel) return FX_Z63_DEBUG_ARGUMENT;
    if (fs->active) return FX_Z63_DEBUG_BUSY;
    if (!io->write_begin || !io->write_chunk || !io->write_finish || !io->abort_write)
        return FX_Z63_DEBUG_UNSUPPORTED;
    const uint32_t len = text_len(rel);
    if (!fx_z63_debug_fs_valid_path(rel, len, 1)) return FX_Z63_DEBUG_DENIED;
    const uint32_t blocked = gate(io);
    if (blocked) {
        audit_text(io, "write_begin", rel, blocked);
        return blocked;
    }
    uint64_t used = 0u;
    const uint32_t total_rc = total_known(io, &used);
    if (total_rc != FX_Z63_DEBUG_OK) {
        audit_text(io, "write_begin", rel, total_rc);
        return total_rc;
    }
    if (total > UINT64_MAX - used) {
        audit_text(io, "write_begin", rel, FX_Z63_DEBUG_NO_SPACE);
        return FX_Z63_DEBUG_NO_SPACE;
    }
    char dir[16];
    if (parent_dir(rel, dir) != UINT32_MAX && dir[0]) {
        if (!io->ensure_dir || io->ensure_dir(io->ctx, dir) != 0)
            return FX_Z63_DEBUG_NOT_READY;
    }
    char tmp[FS_REL_CAP];
    if (!make_tmp(io, rel, tmp)) return FX_Z63_DEBUG_BOUNDS;
    if (io->write_begin(io->ctx, tmp, total) != 0) return FX_Z63_DEBUG_NOT_READY;
    memset(fs, 0, sizeof(*fs));
    fs->active = 1u;
    fs->total = total;
    memcpy(fs->target, rel, len + 1u);
    memcpy(fs->tmp, tmp, text_len(tmp) + 1u);
    audit_text(io, "write_begin", rel, 0u);
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_cardfs_write_chunk(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                                   const uint8_t *data, uint32_t length) {
    if (!fs || !io || !data || !length) return FX_Z63_DEBUG_ARGUMENT;
    if (!fs->active) return FX_Z63_DEBUG_STALE;
    if (length > fs->total - fs->received) return FX_Z63_DEBUG_BOUNDS;
    const uint32_t blocked = gate(io);
    if (blocked) {
        (void)fx_z63_cardfs_write_abort(fs, io);
        return blocked;
    }
    if (io->write_chunk(io->ctx, data, length) != 0) {
        const uint32_t result = FX_Z63_DEBUG_NO_SPACE;
        (void)fx_z63_cardfs_write_abort(fs, io);
        audit_text(io, "write_chunk", fs->target, result);
        return result;
    }
    fs->received += length;
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_cardfs_write_abort(FxZ63CardFs *fs, const FxZ63CardFsIo *io) {
    if (!fs) return FX_Z63_DEBUG_ARGUMENT;
    if (!fs->active) return FX_Z63_DEBUG_OK;
    if (io && io->abort_write) (void)io->abort_write(io->ctx, fs->tmp);
    audit_text(io, "write_abort", fs->target, 0u);
    fx_z63_cardfs_reset(fs);
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_cardfs_write_commit(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                                    uint32_t expected_crc, uint32_t check_mode,
                                    const uint8_t expected_sha[32],
                                    FxZ63DebugFsStat *out) {
    if (!fs || !io || !expected_sha || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (!fs->active) return FX_Z63_DEBUG_STALE;
    /* Atomic replace is SHA-256 gated: CRC-only commits are refused. */
    if (!(check_mode & FX_Z63_DEBUG_FS_CHECK_SHA256)) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t blocked = gate(io);
    if (blocked) {
        (void)fx_z63_cardfs_write_abort(fs, io);
        return blocked;
    }
    if (fs->received != fs->total) {
        (void)fx_z63_cardfs_write_abort(fs, io);
        return FX_Z63_DEBUG_INTEGRITY;
    }
    if (io->write_finish(io->ctx, fs->tmp) != 0) {
        (void)fx_z63_cardfs_write_abort(fs, io);
        return FX_Z63_DEBUG_NOT_READY;
    }
    uint32_t rc = verify_rel(io, fs->tmp, fs->total, check_mode, expected_crc,
                             expected_sha, 0);
    if (rc != FX_Z63_DEBUG_OK) {
        audit_text(io, "write_commit", fs->target, rc);
        (void)fx_z63_cardfs_write_abort(fs, io);
        return rc;
    }
    rc = install_temp(io, fs->tmp, fs->target, fs->total, check_mode,
                      expected_crc, expected_sha, out);
    if (rc != FX_Z63_DEBUG_OK) {
        if (io->abort_write) (void)io->abort_write(io->ctx, fs->tmp);
        audit_text(io, "write_commit", fs->target, rc);
        fx_z63_cardfs_reset(fs);
        return rc;
    }
    audit_text(io, "write_commit", fs->target, 0u);
    fx_z63_cardfs_reset(fs);
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_cardfs_delete(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                              const char *rel, FxZ63DebugFlagResult *out) {
    if (!fs || !io || !rel || !out) return FX_Z63_DEBUG_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (fs->active) return FX_Z63_DEBUG_BUSY;
    if (!fx_z63_debug_fs_valid_path(rel, text_len(rel), 1)) return FX_Z63_DEBUG_DENIED;
    if (!io->stat || !io->remove_path) return FX_Z63_DEBUG_UNSUPPORTED;
    const uint32_t blocked = gate(io);
    if (blocked) {
        audit_text(io, "delete", rel, blocked);
        return blocked;
    }
    uint64_t size = 0u;
    int rc = io->stat(io->ctx, rel, &size);
    if (rc == 1) return FX_Z63_DEBUG_OK;
    if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
    uint32_t seq = 0u;
    rc = (int)backup_existing(io, rel, &seq, 0);
    if (rc != FX_Z63_DEBUG_OK) {
        audit_text(io, "delete", rel, (uint32_t)rc);
        return (uint32_t)rc;
    }
    if (io->remove_path(io->ctx, rel) != 0 ||
        io->stat(io->ctx, rel, &size) != 1) {
        audit_text(io, "delete", rel, FX_Z63_DEBUG_ROLLBACK_FAILED);
        return FX_Z63_DEBUG_ROLLBACK_FAILED;
    }
    out->existed = 1u;
    out->backed_up = 1u;
    out->cleared = 1u;
    audit_text(io, "delete", rel, 0u);
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_cardfs_rollback(FxZ63CardFs *fs, const FxZ63CardFsIo *io,
                                const char *rel, FxZ63DebugFsStat *out) {
    if (!fs || !io || !rel || !out) return FX_Z63_DEBUG_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (fs->active) return FX_Z63_DEBUG_BUSY;
    const uint32_t len = text_len(rel);
    if (!fx_z63_debug_fs_valid_path(rel, len, 1)) return FX_Z63_DEBUG_DENIED;
    if (!io->list_dir || !io->read_at || !io->write_begin || !io->write_chunk ||
        !io->write_finish || !io->rename_path)
        return FX_Z63_DEBUG_UNSUPPORTED;
    const uint32_t blocked = gate(io);
    if (blocked) {
        audit_text(io, "rollback", rel, blocked);
        return blocked;
    }
    uint32_t best_seq = 0u;
    char best_name[64];
    best_name[0] = 0;
    uint64_t best_size = 0u;
    for (uint32_t index = 0u; ; ++index) {
        char name[64];
        uint64_t size = 0u;
        uint32_t is_dir = 0u;
        const int rc = io->list_dir(io->ctx, "BACKUP", index, name, sizeof(name),
                                    &size, &is_dir);
        if (rc == 1) break;
        if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
        if (is_dir) continue;
        uint32_t seq = 0u;
        char target[FX_Z63_DEBUG_FS_MAX_NAME];
        uint32_t tlen = 0u;
        if (!parse_backup_name(name, text_len(name), &seq)) continue;
        if (!read_backup_target(io, seq, target, &tlen)) continue;
        if (tlen != len || !ci_equal_n(target, rel, len)) continue;
        if (seq > best_seq) {
            best_seq = seq;
            memcpy(best_name, name, text_len(name) + 1u);
            best_size = size;
        }
        if (index > 16384u) return FX_Z63_DEBUG_BOUNDS;
    }
    if (!best_seq) {
        audit_text(io, "rollback", rel, FX_Z63_DEBUG_NOT_FOUND);
        return FX_Z63_DEBUG_NOT_FOUND;
    }
    char backup_rel[FS_REL_CAP];
    const uint32_t nlen = text_len(best_name);
    memcpy(backup_rel, "BACKUP/", 7u);
    memcpy(backup_rel + 7u, best_name, nlen + 1u);
    uint64_t used = 0u;
    const uint32_t total_rc = total_known(io, &used);
    if (total_rc != FX_Z63_DEBUG_OK) {
        audit_text(io, "rollback", rel, total_rc);
        return total_rc;
    }
    uint64_t current_size = 0u;
    const int current_rc = io->stat ? io->stat(io->ctx, rel, &current_size) : 1;
    if (current_rc < 0) return FX_Z63_DEBUG_NOT_READY;
    if (best_size > UINT64_MAX - used ||
        (current_rc == 0 && current_size > UINT64_MAX - used))
        return FX_Z63_DEBUG_NO_SPACE;
    char tmp[FS_REL_CAP];
    if (!make_tmp(io, rel, tmp)) return FX_Z63_DEBUG_BOUNDS;
    uint32_t crc = 0u;
    uint8_t sha[32];
    uint32_t rc = read_all_into_temp(io, backup_rel, tmp, best_size, &crc, sha);
    if (rc != FX_Z63_DEBUG_OK) {
        audit_text(io, "rollback", rel, rc);
        return rc;
    }
    rc = verify_rel(io, tmp, best_size, FX_Z63_DEBUG_FS_CHECK_CRC32 | FX_Z63_DEBUG_FS_CHECK_SHA256,
                    crc, sha, 0);
    if (rc == FX_Z63_DEBUG_OK)
        rc = install_replace_no_backup(io, tmp, rel, best_size, crc, sha, out);
    if (rc != FX_Z63_DEBUG_OK && io->abort_write) (void)io->abort_write(io->ctx, tmp);
    audit_text(io, "rollback", rel, rc);
    return rc;
}

#if !defined(FX_Z63_PORT_SLIM_DEBUG)
uint32_t fx_z63_cardfs_list(const FxZ63CardFsIo *io, const char *dir, uint32_t cursor,
                            uint32_t limit, FxZ63DebugFsListEntry *entries,
                            uint32_t *count, uint32_t *total) {
    if (!io || !io->list_dir || !entries || !count || !total)
        return FX_Z63_DEBUG_ARGUMENT;
    *count = 0u;
    *total = 0u;
    if (!fx_z63_debug_fs_valid_dir(dir ? dir : "", dir ? text_len(dir) : 0u, 0))
        return FX_Z63_DEBUG_DENIED;
    if (!limit || limit > FX_Z63_DEBUG_FS_LIST_PAGE) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t dir_len = dir ? text_len(dir) : 0u;
    const int in_backup = dir_len == 6u && ci_equal_n(dir, "BACKUP", 6u);
    uint32_t started = 0u;
    uint32_t seen = 0u;
    for (uint32_t index = 0u; ; ++index) {
        /* Entry zero pays for the whole directory pass; budget what follows. */
        if (index == 1u && io->now_ms) started = io->now_ms(io->ctx);
        if (index && io->now_ms &&
            (uint32_t)(io->now_ms(io->ctx) - started) > FX_Z63_DEBUG_FS_LIST_BUDGET_MS)
            return FX_Z63_DEBUG_BUSY;
        char name[64];
        uint64_t size = 0u;
        uint32_t is_dir = 0u;
        const int rc = io->list_dir(io->ctx, dir ? dir : "", index, name,
                                    sizeof(name), &size, &is_dir);
        if (rc == 1) break;
        if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
        const uint32_t nlen = text_len(name);
        if (!nlen || nlen >= FX_Z63_DEBUG_FS_MAX_NAME) continue;
        if ((nlen == 1u && name[0] == '.') ||
            (nlen == 2u && name[0] == '.' && name[1] == '.')) continue;
        char rel[FS_REL_CAP];
        if (dir_len) {
            if (dir_len + 1u + nlen >= FS_REL_CAP) continue;
            memcpy(rel, dir, dir_len);
            rel[dir_len] = '/';
            memcpy(rel + dir_len + 1u, name, nlen + 1u);
        } else {
            if (nlen >= FS_REL_CAP) continue;
            memcpy(rel, name, nlen + 1u);
        }
        if (!in_backup && dir_len == 0u) {
            if (is_dir) {
                if (!fx_z63_debug_fs_valid_dir(name, nlen, 0)) continue;
            } else if (!fx_z63_debug_fs_valid_path(rel, nlen, 0)) {
                continue;
            }
        }
        if (seen >= cursor && *count < limit) {
            FxZ63DebugFsListEntry *e = &entries[*count];
            memset(e, 0, sizeof(*e));
            if (nlen + dir_len + (dir_len ? 1u : 0u) >= FX_Z63_DEBUG_FS_MAX_NAME) continue;
            memcpy(e->name, rel, text_len(rel) + 1u);
            e->size = size;
            e->flags = is_dir ? 1u : (in_backup ? 2u : 0u);
            ++(*count);
        }
        ++seen;
        ++(*total);
        if (index > 1024u) return FX_Z63_DEBUG_BOUNDS;
    }
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_cardfs_backups(const FxZ63CardFsIo *io, const char *filter,
                               uint32_t cursor, uint32_t limit,
                               FxZ63DebugBackupRecord *entries,
                               uint32_t *count, uint32_t *total) {
    if (!io || !io->list_dir || !entries || !count || !total)
        return FX_Z63_DEBUG_ARGUMENT;
    *count = 0u;
    *total = 0u;
    const uint32_t filter_len = filter ? text_len(filter) : 0u;
    uint32_t matches = 0u;
    for (uint32_t index = 0u; ; ++index) {
        char name[64];
        uint64_t size = 0u;
        uint32_t is_dir = 0u;
        const int rc = io->list_dir(io->ctx, "BACKUP", index, name, sizeof(name),
                                    &size, &is_dir);
        if (rc == 1) break;
        if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
        if (is_dir) continue;
        uint32_t seq = 0u;
        char target[FX_Z63_DEBUG_FS_MAX_NAME];
        uint32_t tlen = 0u;
        if (!parse_backup_name(name, text_len(name), &seq)) continue;
        if (filter_len && (!read_backup_target(io, seq, target, &tlen) ||
                           tlen != filter_len || !ci_equal_n(target, filter, filter_len)))
            continue;
        ++matches;
        if (index > 1024u) return FX_Z63_DEBUG_BOUNDS;
    }
    *total = matches;
    if (!limit || limit > FX_Z63_DEBUG_FS_LIST_PAGE) return FX_Z63_DEBUG_ARGUMENT;
    uint32_t last_seq = UINT32_MAX;
    for (uint32_t rank = 0u; rank < matches && *count < limit; ++rank) {
        uint32_t best_seq = 0u;
        char best_name[64];
        best_name[0] = 0;
        uint64_t best_size = 0u;
        for (uint32_t index = 0u; ; ++index) {
            char name[64];
            uint64_t size = 0u;
            uint32_t is_dir = 0u;
            const int rc = io->list_dir(io->ctx, "BACKUP", index, name, sizeof(name),
                                        &size, &is_dir);
            if (rc == 1) break;
            if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
            if (is_dir) continue;
            uint32_t seq = 0u;
            char target[FX_Z63_DEBUG_FS_MAX_NAME];
            uint32_t tlen = 0u;
            if (!parse_backup_name(name, text_len(name), &seq)) continue;
            if (filter_len && (!read_backup_target(io, seq, target, &tlen) ||
                               tlen != filter_len || !ci_equal_n(target, filter, filter_len)))
                continue;
            if (seq >= last_seq) continue;
            if (seq > best_seq) {
                best_seq = seq;
                memcpy(best_name, name, text_len(name) + 1u);
                best_size = size;
            }
        }
        if (!best_seq) break;
        last_seq = best_seq;
        if (rank < cursor) continue;
        char target[FX_Z63_DEBUG_FS_MAX_NAME];
        uint32_t tlen = 0u;
        if (!read_backup_target(io, best_seq, target, &tlen)) continue;
        FxZ63DebugBackupRecord *e = &entries[*count];
        memset(e, 0, sizeof(*e));
        memcpy(e->target, target, tlen + 1u);
        e->sequence = best_seq;
        e->size = best_size;
        ++(*count);
    }
    return FX_Z63_DEBUG_OK;
}

#endif

uint32_t fx_z63_cardfs_audit_read(const FxZ63CardFsIo *io, uint64_t offset,
                                  uint32_t length, uint8_t *out, uint32_t *actual,
                                  uint64_t *total) {
    if (!io || !io->read_at || !out || !actual || !total) return FX_Z63_DEBUG_ARGUMENT;
    *actual = 0u;
    *total = 0u;
    int rc = io->read_at(io->ctx, "AUDIT.LOG", offset, out, length, actual, total);
    if (rc == 1) {
        *actual = 0u;
        *total = 0u;
        return FX_Z63_DEBUG_OK;
    }
    return rc < 0 ? FX_Z63_DEBUG_NOT_READY : FX_Z63_DEBUG_OK;
}

/* Whole-subtree A:\FENESTRA\ whitelist. The caller always prepends
 * FX_Z63_CONFIG_DIR (A:\FENESTRA\); this validator only accepts a relative
 * path below it and rejects any escape, absolute/drive form, control byte,
 * DOS device name or internal BACKUP/AUDIT write. No camera Flash, NOR, NVM
 * or firmware primitive exists behind this path surface. */
static int ascii_upper_i(char c) { return (c>='a'&&c<='z')?c-('a'-'A'):c; }
static int slice_ci(const char *text,const char *allowed,uint32_t length) {
    uint32_t i=0u;
    for(;i<length;++i) { if(!allowed[i]||ascii_upper_i(text[i])!=ascii_upper_i(allowed[i])) return 0; }
    return allowed[i]==0;
}
static int reserved_dos(const char *name,uint32_t length) {
    static const char *const reserved[] = {"CON","PRN","AUX","NUL"};
    uint32_t base=0u; while(base<length && name[base]!='.') ++base;
    if(base==3u) { for(uint32_t i=0u;i<4u;++i) if(slice_ci(name,reserved[i],3u)) return 1; }
    if(base==4u && (ascii_upper_i(name[0])=='C'||ascii_upper_i(name[0])=='L') &&
       (ascii_upper_i(name[1])=='O'||ascii_upper_i(name[1])=='P') &&
       (ascii_upper_i(name[2])=='M'||ascii_upper_i(name[2])=='T') &&
       name[3]>='1'&&name[3]<='9') return 1;
    return 0;
}
static int segment_ok(const char *s,uint32_t length,int allow_tilde) {
    if(!s || !length || length>31u) return 0;
    if(s[0]=='.' || s[length-1u]=='.' || s[length-1u]==' ') return 0;
    for(uint32_t i=0u;i<length;++i) {
        const unsigned char ch=(unsigned char)s[i];
        if(ch<=0x20u || ch>=0x7fu) return 0;
        const int alpha=(ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z');
        const int digit=ch>='0'&&ch<='9';
        if(!alpha && !digit && ch!='.' && ch!='_' && ch!='-' && ch!='+' && !(allow_tilde&&ch=='~')) return 0;
    }
    return !reserved_dos(s,length);
}
static int path_is_audit(const char *name,uint32_t length) {
    return length==9u && slice_ci(name,"AUDIT.LOG",9u);
}
static int path_backup_prefix(const char *name,uint32_t length) {
    return length>=7u && slice_ci(name,"BACKUP/",7u);
}
int fx_z63_debug_fs_valid_name(const char *name,uint32_t length) {
    if(!name || !length || length>=FX_Z63_DEBUG_FS_MAX_NAME) return 0;
    for(uint32_t i=0u;i<length;++i) if(name[i]=='/') return 0;
    if(!segment_ok(name,length,0)) return 0;
    if(path_is_audit(name,length)) return 0;
    return 1;
}
int fx_z63_debug_fs_valid_dir(const char *name,uint32_t length,int write) {
    if(!name || !length) return 1; /* FENESTRA root */
    if(write && length==6u && slice_ci(name,"BACKUP",6u)) return 0;
    return segment_ok(name,length,0);
}
int fx_z63_debug_fs_valid_path(const char *name,uint32_t length,int write) {
    if(!name || !length || length>=FX_Z63_DEBUG_FS_PATH_MAX) return 0;
    uint32_t segs=0u,start=0u;
    int backup=0;
    for(uint32_t i=0u;i<=length;++i) {
        const int end=(i==length);
        if(!end) {
            const unsigned char ch=(unsigned char)name[i];
            if(ch=='\\'||ch==':'||ch=='*'||ch=='?'||ch=='"'||ch=='<'||ch=='>'||ch=='|'||ch<=0x20u||ch>=0x7fu)
                return 0;
            if(ch!='/') continue;
        }
        const uint32_t seg_len=i-start;
        if(!seg_len) return 0;
        if(seg_len==1u && name[start]=='.') return 0;
        if(seg_len==2u && name[start]=='.' && name[start+1u]=='.') return 0;
        if(++segs>8u) return 0;
        if(segs==1u) backup=seg_len==6u && slice_ci(name+start,"BACKUP",6u);
        else backup=0;
        const int allow_tilde=!write && segs>=1u && path_backup_prefix(name,length);
        if(!segment_ok(name+start,seg_len,allow_tilde)) return 0;
        start=i+1u;
    }
    if(write && path_backup_prefix(name,length)) return 0;
    if(write && path_is_audit(name,length)) return 0;
    (void)backup;
    return 1;
}
int fx_z63_debug_fs_is_backup_path(const char *name) {
    return name && path_backup_prefix(name,text_len(name));
}
int fx_z63_debug_fs_backup_encode(const char *path,char *out,uint32_t capacity) {
    if(!path || !out || !capacity) return 0;
    uint32_t n=0u; while(path[n]) ++n;
    if(n>=capacity) return 0;
    for(uint32_t i=0u;i<n;++i) {
        const char ch=path[i];
        if(ch=='/') out[i]='~';
        else if(ch=='~'||ch=='\\'||ch==':'||ch<=0x20||ch>=0x7f) return 0;
        else out[i]=ch;
    }
    out[n]=0; return 1;
}
uint32_t fx_z63_debug_crc32_update(uint32_t crc,const uint8_t *data,uint32_t bytes) {
    uint32_t c=crc;
    for(uint32_t i=0u;i<bytes;++i) {
        c^=data[i];
        for(uint32_t bit=0u;bit<8u;++bit) {
            const uint32_t mask=(uint32_t)(-(int32_t)(c&1u));
            c=(c>>1)^(UINT32_C(0xedb88320)&mask);
        }
    }
    return c;
}
uint32_t fx_z63_debug_crc32_final(uint32_t crc) { return ~crc; }
