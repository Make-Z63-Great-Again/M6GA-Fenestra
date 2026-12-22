#include "z63_debug_bridge.h"
#include "z63_debug_card_fs.h"
#include "fenestra_memory.h"
#include "fenestra_sha256.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define MAX_FILES 16u
#define MAX_FILE_BYTES 8192u

typedef struct {
    char name[96];
    uint32_t len;
    uint8_t data[MAX_FILE_BYTES];
} Entry;

typedef struct {
    Entry files[MAX_FILES];
    uint32_t count;
    char active[96];
    uint32_t gate;
    uint32_t fail_write;
    uint32_t total_override_flag;
    uint64_t total_override;
    uint32_t total_ex_result;
    uint32_t now;
    char audit[2048];
    uint32_t audit_len;
} Fake;

static uint32_t slen(const char *s) {
    uint32_t n = 0u;
    while (s && s[n]) ++n;
    return n;
}

static Entry *find_entry(Fake *f, const char *name, int *index) {
    for (uint32_t i = 0u; i < f->count; ++i) {
        if (strcmp(f->files[i].name, name) == 0) {
            if (index) *index = (int)i;
            return &f->files[i];
        }
    }
    return 0;
}

static int remove_entry(Fake *f, const char *name) {
    int index = -1;
    if (!find_entry(f, name, &index)) return -1;
    for (uint32_t i = (uint32_t)index + 1u; i < f->count; ++i)
        f->files[i - 1u] = f->files[i];
    --f->count;
    return 0;
}

static int f_stat(void *ctx, const char *rel, uint64_t *size) {
    Fake *f = ctx;
    Entry *e = find_entry(f, rel, 0);
    if (!e) return 1;
    if (size) *size = e->len;
    return 0;
}

static int f_read_at(void *ctx, const char *rel, uint64_t offset, uint8_t *out,
                     uint32_t length, uint32_t *actual, uint64_t *total) {
    Fake *f = ctx;
    Entry *e = find_entry(f, rel, 0);
    if (!e) return 1;
    if (actual) *actual = 0u;
    if (total) *total = e->len;
    if (!out || !actual || offset >= e->len) {
        if (actual) *actual = 0u;
        return 0;
    }
    uint32_t take = e->len - (uint32_t)offset;
    if (take > length) take = length;
    memcpy(out, e->data + offset, take);
    *actual = take;
    return 0;
}

static int f_write_begin(void *ctx, const char *rel, uint64_t total) {
    Fake *f = ctx;
    if (total > MAX_FILE_BYTES) return 1;
    /* Mirror the stock open: the basename must be a single-extension 8.3 name. */
    const char *base = strrchr(rel, '/');
    base = base ? base + 1 : rel;
    const char *dot = strrchr(base, '.');
    const uint32_t stem = (uint32_t)((dot ? dot : base + slen(base)) - base);
    if (!dot || strchr(dot + 1, '.') || stem == 0u || stem > 8u ||
        slen(dot + 1) > 3u)
        return 1;
    (void)remove_entry(f, rel);
    if (f->count >= MAX_FILES) return 1;
    Entry *e = &f->files[f->count++];
    memset(e, 0, sizeof(*e));
    memcpy(e->name, rel, slen(rel) + 1u);
    memcpy(f->active, rel, slen(rel) + 1u);
    return 0;
}

static int f_write_chunk(void *ctx, const uint8_t *data, uint32_t length) {
    Fake *f = ctx;
    if (f->fail_write) return 2;
    Entry *e = find_entry(f, f->active, 0);
    if (!e || e->len + length > MAX_FILE_BYTES) return 2;
    memcpy(e->data + e->len, data, length);
    e->len += length;
    return 0;
}

static int f_write_finish(void *ctx, const char *rel) {
    Fake *f = ctx;
    (void)rel;
    f->active[0] = 0;
    return 0;
}

static int f_abort_write(void *ctx, const char *rel) {
    Fake *f = ctx;
    (void)remove_entry(f, rel);
    f->active[0] = 0;
    return 0;
}

static int f_rename(void *ctx, const char *from, const char *to) {
    Fake *f = ctx;
    Entry *src = find_entry(f, from, 0);
    if (!src || find_entry(f, to, 0)) return -1;
    memcpy(src->name, to, slen(to) + 1u);
    return 0;
}

static int f_remove(void *ctx, const char *rel) {
    return remove_entry(ctx, rel);
}

static int f_ensure_dir(void *ctx, const char *rel) {
    (void)ctx;
    (void)rel;
    return 0;
}

typedef struct {
    char name[64];
    uint64_t size;
    uint32_t is_dir;
} ListRow;

static int list_gather(Fake *f, const char *dir, ListRow *rows, uint32_t *count) {
    uint32_t n = 0u;
    const uint32_t dlen = slen(dir);
    for (uint32_t i = 0u; i < f->count; ++i) {
        const char *name = f->files[i].name;
        if (dlen) {
            if (strncmp(name, dir, dlen) != 0 || name[dlen] != '/') continue;
            const char *base = name + dlen + 1u;
            if (strchr(base, '/')) {
                /* nested child directory row */
                char sub[64];
                uint32_t cut = 0u;
                while (base[cut] && base[cut] != '/' && cut + 1u < sizeof(sub)) {
                    sub[cut] = base[cut];
                    ++cut;
                }
                sub[cut] = 0;
                int found = 0;
                for (uint32_t k = 0u; k < n; ++k)
                    if (rows[k].is_dir && strcmp(rows[k].name, sub) == 0) found = 1;
                if (!found && n < 64u) {
                    memcpy(rows[n].name, sub, cut + 1u);
                    rows[n].size = 0u;
                    rows[n].is_dir = 1u;
                    ++n;
                }
                continue;
            }
            int found = 0;
            for (uint32_t k = 0u; k < n; ++k)
                if (!rows[k].is_dir && strcmp(rows[k].name, base) == 0) found = 1;
            if (!found && n < 64u) {
                memcpy(rows[n].name, base, slen(base) + 1u);
                rows[n].size = f->files[i].len;
                rows[n].is_dir = 0u;
                ++n;
            }
        } else {
            const char *slash = strchr(name, '/');
            if (!slash) {
                if (n < 64u) {
                    memcpy(rows[n].name, name, slen(name) + 1u);
                    rows[n].size = f->files[i].len;
                    rows[n].is_dir = 0u;
                    ++n;
                }
            } else {
                uint32_t cut = (uint32_t)(slash - name);
                char sub[64];
                if (cut < sizeof(sub)) {
                    memcpy(sub, name, cut);
                    sub[cut] = 0;
                    int found = 0;
                    for (uint32_t k = 0u; k < n; ++k)
                        if (rows[k].is_dir && strcmp(rows[k].name, sub) == 0) found = 1;
                    if (!found && n < 64u) {
                        memcpy(rows[n].name, sub, cut + 1u);
                        rows[n].size = 0u;
                        rows[n].is_dir = 1u;
                        ++n;
                    }
                }
            }
        }
    }
    *count = n;
    return 0;
}

static int f_list_dir(void *ctx, const char *dir, uint32_t index, char *name,
                      uint32_t cap, uint64_t *size, uint32_t *is_dir) {
    Fake *f = ctx;
    ListRow rows[64];
    uint32_t count = 0u;
    (void)list_gather(f, dir ? dir : "", rows, &count);
    if (index >= count) return 1;
    const uint32_t n = slen(rows[index].name);
    if (n + 1u > cap) return -1;
    memcpy(name, rows[index].name, n + 1u);
    if (size) *size = rows[index].size;
    if (is_dir) *is_dir = rows[index].is_dir;
    return 0;
}

static int f_audit_append(void *ctx, const char *line, uint32_t length) {
    Fake *f = ctx;
    if (f->audit_len + length >= sizeof(f->audit)) return -1;
    memcpy(f->audit + f->audit_len, line, length);
    f->audit_len += length;
    return 0;
}

static uint32_t f_now_ms(void *ctx) {
    Fake *f = ctx;
    return ++f->now;
}

static uint32_t f_gate(void *ctx) {
    return ((Fake *)ctx)->gate;
}

static uint64_t f_total(void *ctx) {
    Fake *f = ctx;
    if (f->total_override_flag) return f->total_override;
    uint64_t total = 0u;
    for (uint32_t i = 0u; i < f->count; ++i) total += f->files[i].len;
    return total;
}

static uint32_t f_total_ex(void *ctx, uint64_t *used) {
    Fake *f = ctx;
    if (f->total_ex_result != FX_Z63_DEBUG_OK) {
        *used = 0u;
        return f->total_ex_result;
    }
    *used = f_total(ctx);
    return FX_Z63_DEBUG_OK;
}

static FxZ63CardFsIo make_io(Fake *f) {
    FxZ63CardFsIo io = {
        f, f_stat, f_read_at, f_write_begin, f_write_chunk, f_write_finish,
        f_abort_write, f_rename, f_remove, f_ensure_dir, f_list_dir,
        f_audit_append, f_now_ms, f_gate, f_total, f_total_ex,
    };
    return io;
}

static void digest(const uint8_t *data, uint32_t len, uint32_t *crc, uint8_t sha[32]) {
    *crc = fx_z63_debug_crc32_final(
        fx_z63_debug_crc32_update(UINT32_C(0xffffffff), data, len));
    FxSha256 s;
    fx_sha256_init(&s);
    assert(fx_sha256_update(&s, data, len) == 0);
    fx_sha256_final(&s, sha);
}

int main(void) {
    /* Path whitelist and escape attempts. */
    assert(fx_z63_debug_fs_valid_path("GATE.CFG", 8u, 1));
    assert(fx_z63_debug_fs_valid_path("debug.wlm", 9u, 1));
    assert(fx_z63_debug_fs_valid_path("cfg.jsn", 7u, 1));
    assert(fx_z63_debug_fs_valid_path("ZH_CN.HIF", 9u, 1));
    assert(fx_z63_debug_fs_valid_path("PORTS/P_236BBD.BIN", 18u, 1));
    assert(fx_z63_debug_fs_valid_path("FONTS/ZH_CN.HIF", 15u, 1));
    assert(fx_z63_debug_fs_valid_path("SND/SHUT1.WAV", 13u, 1));
    assert(fx_z63_debug_fs_valid_path("data.NOR", 8u, 1));
    assert(fx_z63_debug_fs_valid_path("B_236BBD.FLG", 12u, 0));
    /* Plan A owner decision: the whole A:FENESTRA subtree is writable. */
    assert(fx_z63_debug_fs_valid_path("SUB/x.CFG", 9u, 1));
    assert(fx_z63_debug_fs_valid_path("LUTS/FUJI.CUBE", 14u, 1));
    assert(fx_z63_debug_fs_valid_path("BOOT.BIN", 8u, 1));
    assert(fx_z63_debug_fs_valid_path("evil.exe", 8u, 1));
    assert(fx_z63_debug_fs_valid_path("x.TMP", 5u, 1));
    assert(fx_z63_debug_fs_valid_path("A/B/C/D/E.TXT", 13u, 1));
    assert(!fx_z63_debug_fs_valid_path("../GATE.CFG", 11u, 1));
    assert(!fx_z63_debug_fs_valid_path("A:\\GATE.CFG", 11u, 1));
    assert(!fx_z63_debug_fs_valid_path("/GATE.CFG", 9u, 1));
    assert(!fx_z63_debug_fs_valid_path("PORTS/../GATE.CFG", 18u, 1));
    assert(!fx_z63_debug_fs_valid_path("PORTS//X.BIN", 13u, 1));
    assert(!fx_z63_debug_fs_valid_path("BACKUP/x.CFG", 14u, 1));
    assert(!fx_z63_debug_fs_valid_path("AUDIT.LOG", 9u, 1));
    assert(!fx_z63_debug_fs_valid_path("CON.WLM", 7u, 1));
    assert(!fx_z63_debug_fs_valid_path("PORTS/CON.WLM", 13u, 1));
    assert(!fx_z63_debug_fs_valid_path("x*name.CFG", 10u, 1));
    assert(!fx_z63_debug_fs_valid_path("a b.CFG", 7u, 1));
    assert(!fx_z63_debug_fs_valid_path(".CFG", 4u, 1));

    Fake fake;
    memset(&fake, 0, sizeof(fake));
    fake.count = 1u;
    memcpy(fake.files[0].name, "GATE.CFG", 9u);
    memcpy(fake.files[0].data, "old", 3u);
    fake.files[0].len = 3u;
    const FxZ63CardFsIo io = make_io(&fake);
    FxZ63CardFs fs;
    fx_z63_cardfs_reset(&fs);

    /* Recording/card-busy and low-power refusals happen before any temp file. */
    fake.gate = FX_Z63_DEBUG_BUSY;
    assert(fx_z63_cardfs_write_begin(&fs, &io, "GATE.CFG", 3u) == FX_Z63_DEBUG_BUSY);
    assert(fake.count == 1u && !fs.active);
    fake.gate = FX_Z63_DEBUG_LOW_POWER;
    assert(fx_z63_cardfs_write_begin(&fs, &io, "GATE.CFG", 3u) == FX_Z63_DEBUG_LOW_POWER);
    FxZ63DebugFlagResult del;
    assert(fx_z63_cardfs_delete(&fs, &io, "GATE.CFG", &del) == FX_Z63_DEBUG_LOW_POWER);
    FxZ63DebugFsStat st;
    assert(fx_z63_cardfs_rollback(&fs, &io, "GATE.CFG", &st) == FX_Z63_DEBUG_LOW_POWER);
    assert(fake.count == 1u);
    fake.gate = 0u;

    /* There is no size quota: only a really full card (failed write) refuses. */
    fake.total_override_flag = 1u;
    fake.total_override = FX_Z63_DEBUG_FS_MAX_TOTAL_BYTES;
    assert(fx_z63_cardfs_write_begin(&fs, &io, "NEW.WLM", 4u) == FX_Z63_DEBUG_OK);
    assert(fx_z63_cardfs_write_abort(&fs, &io) == FX_Z63_DEBUG_OK);
    assert(fake.count == 1u && !fs.active);
    fake.total_override_flag = 0u;

    /* A bounded total scan that times out is reported explicitly, not quota. */
    fake.total_ex_result = FX_Z63_DEBUG_TIMEOUT;
    assert(fx_z63_cardfs_write_begin(&fs, &io, "NEW.WLM", 4u) == FX_Z63_DEBUG_TIMEOUT);
    assert(fake.count == 1u && !fs.active);
    assert(strstr(fake.audit, "op=write_begin") != 0 &&
           strstr(fake.audit, "result=13") != 0);
    fake.total_ex_result = FX_Z63_DEBUG_OK;

    /* Checksum mismatch aborts temp and never touches destination or backup. */
    static const uint8_t payload[] = "new";
    uint32_t crc = 0u;
    uint8_t sha[32];
    digest(payload, 3u, &crc, sha);
    assert(fx_z63_cardfs_write_begin(&fs, &io, "GATE.CFG", 3u) == FX_Z63_DEBUG_OK);
    assert(fx_z63_cardfs_write_chunk(&fs, &io, payload, 3u) == FX_Z63_DEBUG_OK);
    assert(fx_z63_cardfs_write_commit(&fs, &io, crc ^ 1u,
                                      FX_Z63_DEBUG_FS_CHECK_CRC32 |
                                      FX_Z63_DEBUG_FS_CHECK_SHA256, sha, &st)
           == FX_Z63_DEBUG_INTEGRITY);
    assert(!fs.active);
    uint64_t size = 0u;
    assert(f_stat(&fake, "GATE.CFG", &size) == 0 && size == 3u);
    Entry *gate = find_entry(&fake, "GATE.CFG", 0);
    assert(gate && memcmp(gate->data, "old", 3u) == 0);
    assert(fake.count == 1u);

    /* Card write error maps to NO_SPACE and cleans up TMP. */
    assert(fx_z63_cardfs_write_begin(&fs, &io, "GATE.CFG", 3u) == FX_Z63_DEBUG_OK);
    fake.fail_write = 1u;
    assert(fx_z63_cardfs_write_chunk(&fs, &io, payload, 3u) == FX_Z63_DEBUG_NO_SPACE);
    fake.fail_write = 0u;
    assert(!fs.active && fake.count == 1u);

    /* An interrupted upload (USB disconnect) discards only its temp file. */
    assert(fx_z63_cardfs_write_begin(&fs, &io, "GATE.CFG", 3u) == FX_Z63_DEBUG_OK);
    assert(fx_z63_cardfs_write_chunk(&fs, &io, payload, 1u) == FX_Z63_DEBUG_OK);
    assert(fx_z63_cardfs_write_abort(&fs, &io) == FX_Z63_DEBUG_OK);
    assert(!fs.active);
    gate = find_entry(&fake, "GATE.CFG", 0);
    assert(gate && gate->len == 3u && memcmp(gate->data, "old", 3u) == 0);
    uint32_t leftovers = 0u;
    for (uint32_t i = 0u; i < fake.count; ++i)
        if (strstr(fake.files[i].name, ".NEW") != 0) ++leftovers;
    assert(leftovers == 0u);

    /* Successful replace backs up old content; rollback restores it. */
    assert(fx_z63_cardfs_write_begin(&fs, &io, "GATE.CFG", 3u) == FX_Z63_DEBUG_OK);
    assert(fs.tmp[0] == 'F' && fs.tmp[1] == 'X' && slen(fs.tmp) == 12u &&
           strstr(fs.tmp, ".NEW") == fs.tmp + 8u);
    assert(fx_z63_cardfs_write_chunk(&fs, &io, payload, 3u) == FX_Z63_DEBUG_OK);
    assert(fx_z63_cardfs_write_commit(&fs, &io, crc,
                                      FX_Z63_DEBUG_FS_CHECK_CRC32 |
                                      FX_Z63_DEBUG_FS_CHECK_SHA256, sha, &st)
           == FX_Z63_DEBUG_OK);
    gate = find_entry(&fake, "GATE.CFG", 0);
    assert(gate && gate->len == 3u && memcmp(gate->data, "new", 3u) == 0);
    FxZ63DebugBackupRecord backups[8];
    uint32_t count = 0u, total = 0u;
    assert(fx_z63_cardfs_backups(&io, "GATE.CFG", 0u, 8u, backups, &count, &total)
           == FX_Z63_DEBUG_OK);
    assert(total == 1u && count == 1u && backups[0].sequence == 1u &&
           strcmp(backups[0].target, "GATE.CFG") == 0 && backups[0].size == 3u);
    /* Backups are 8.3 pairs the stock exFAT open accepts: <8hex>.BAK + .TXT */
    assert(find_entry(&fake, "BACKUP/00000001.BAK", 0) != 0 &&
           find_entry(&fake, "BACKUP/00000001.TXT", 0) != 0);
    for (uint32_t i = 0u; i < fake.count; ++i) {
        const char *base = strrchr(fake.files[i].name, '/');
        base = base ? base + 1 : fake.files[i].name;
        const char *dot = strrchr(base, '.');
        assert(dot && !strchr(dot + 1, '.') && (uint32_t)(dot - base) <= 8u &&
               slen(dot + 1) <= 3u);
    }
    assert(fx_z63_cardfs_rollback(&fs, &io, "GATE.CFG", &st) == FX_Z63_DEBUG_OK);
    gate = find_entry(&fake, "GATE.CFG", 0);
    assert(gate && gate->len == 3u && memcmp(gate->data, "old", 3u) == 0);
    assert(fx_z63_cardfs_backups(&io, 0, 0u, 8u, backups, &count, &total) == FX_Z63_DEBUG_OK);
    assert(total == 1u);

    /* Nested whitelisted path write and list. */
    static const uint8_t port[] = "port";
    digest(port, 4u, &crc, sha);
    assert(fx_z63_cardfs_write_begin(&fs, &io, "PORTS/P_236BBD.BIN", 4u) == FX_Z63_DEBUG_OK);
    assert(fx_z63_cardfs_write_chunk(&fs, &io, port, 4u) == FX_Z63_DEBUG_OK);
    assert(fx_z63_cardfs_write_commit(&fs, &io, crc,
                                      FX_Z63_DEBUG_FS_CHECK_CRC32 |
                                      FX_Z63_DEBUG_FS_CHECK_SHA256, sha, &st)
           == FX_Z63_DEBUG_OK);
    FxZ63DebugFsListEntry entries[8];
    assert(fx_z63_cardfs_list(&io, "", 0u, 8u, entries, &count, &total) == FX_Z63_DEBUG_OK);
    assert(total == 3u && count == 3u);
    int saw_ports = 0, saw_gate = 0;
    for (uint32_t i = 0u; i < count; ++i) {
        if (strcmp(entries[i].name, "PORTS") == 0 && (entries[i].flags & 1u))
            saw_ports = 1;
        if (strcmp(entries[i].name, "GATE.CFG") == 0)
            saw_gate = 1;
    }
    assert(saw_ports && saw_gate);
    assert(fx_z63_cardfs_list(&io, "PORTS", 0u, 8u, entries, &count, &total)
           == FX_Z63_DEBUG_OK);
    assert(total == 1u && count == 1u &&
           strcmp(entries[0].name, "PORTS/P_236BBD.BIN") == 0 &&
           entries[0].size == 4u);

    /* Delete creates a backup, then rollback restores the deleted file. */
    assert(fx_z63_cardfs_delete(&fs, &io, "GATE.CFG", &del) == FX_Z63_DEBUG_OK);
    assert(del.existed && del.backed_up && del.cleared);
    assert(f_stat(&fake, "GATE.CFG", &size) == 1);
    assert(fx_z63_cardfs_rollback(&fs, &io, "GATE.CFG", &st) == FX_Z63_DEBUG_OK);
    gate = find_entry(&fake, "GATE.CFG", 0);
    assert(gate && gate->len == 3u && memcmp(gate->data, "old", 3u) == 0);

    /* Audit log captured card operations. */
    assert(fake.audit_len > 0u && strstr(fake.audit, "write_commit") != 0 &&
           strstr(fake.audit, "rollback") != 0 && strstr(fake.audit, "delete") != 0);
    printf("Z63_CARD_FS_OK\n");
    return 0;
}
