#include "z63_card_write.h"
#include "../port.h"
#include "../port_drive.h"
#include "../save_diag.h"
#include "../../../card_boot_native.h"
#include "fenestra_text.h"

#include <stdatomic.h>

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern int fx_z63_port_media_removed(void);
extern int fx_z63_item51_record_busy(void);

#define CREATE_NEW 0x101u
#define CREATE_REPLACE 0x301u
#define STOCK_CREATE 0x302u
#define PATH_MAX_BYTES 128u

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

static int same(const char *part, uint32_t n, const char *word)
{
    uint32_t i = 0u;
    for (; i < n; ++i)
        if (!word[i] || upper(part[i]) != word[i])
            return 0;
    return !word[i];
}

static int ends(const char *part, uint32_t n, const char *tail)
{
    uint32_t t = 0u;
    while (tail[t])
        ++t;
    return n >= t && same(part + (n - t), t, tail);
}

static int folder_allowed(const char *part, uint32_t n)
{
    static const char *const kept[] = {"PORTS", "PLUGINS", "FONTS", "MODELS", "NVM"};
    for (uint32_t i = 0u; i < sizeof(kept) / sizeof(kept[0]); ++i)
        if (same(part, n, kept[i]))
            return 0;
    return 1;
}

static int file_allowed(const char *part, uint32_t n, uint32_t top)
{
    static const char *const kept[] = {
        "GATE.CFG", "GATE.NEW", "LUT.CFG", "LUT.NEW", "BOOT.LOG",
        "BOOTDIAG.TXT", "BOOTREC.TXT", "LOADTIME.TXT", "DIAG.TXT", "DIAG.NEW"};
    if (ends(part, n, ".BIN") || ends(part, n, ".WLM"))
        return 0;
    if (!top)
        return 1;
    const char first = upper(part[0]);
    if (n >= 2u && part[1] == '_' && (first == 'S' || first == 'B' || first == 'P'))
        return 0;
    for (uint32_t i = 0u; i < sizeof(kept) / sizeof(kept[0]); ++i)
        if (same(part, n, kept[i]))
            return 0;
    return 1;
}

int z63_svc_card_write_allowed(const char *name, uint32_t name_bytes)
{
    if (!name)
        return 0;
    uint32_t len = 0u;
    while (len < name_bytes && name[len])
        ++len;
    if (!len || len == name_bytes || len >= PATH_MAX_BYTES)
        return 0;
    uint32_t at = 0u;
    const int absolute = len >= 2u && name[1] == ':';
    if (absolute) {
        const char boot = z63_port_drive();
        const char drv = upper(name[0]);
        if (!(drv == 'A' || (boot == 'B' && drv == 'B')) ||
            len < 4u || (name[2] != '\\' && name[2] != '/'))
            return 0;
        at = 3u;
    }
    const char *part[3];
    uint32_t bytes[3], parts = 0u, start = at;
    for (uint32_t i = at; i <= len; ++i) {
        const unsigned char c = (unsigned char)name[i];
        if (i < len && c != '\\' && c != '/') {
            if (c < 0x20u || c == 0x7fu || c == ':' || c == '*' || c == '?' ||
                c == '"' || c == '<' || c == '>' || c == '|')
                return 0;
            continue;
        }
        const uint32_t n = i - start;
        /* A name with a dot or space at the end means another file on FAT. */
        if (!n || parts == 3u || name[start] == ' ' || name[i - 1u] == ' ' || name[i - 1u] == '.')
            return 0;
        part[parts] = name + start;
        bytes[parts++] = n;
        start = i + 1u;
    }
    uint32_t first = 0u;
    if (absolute) {
        if (!same(part[0], bytes[0], "FENESTRA"))
            return 0;
        first = 1u;
    }
    const uint32_t below = parts - first;
    if (below < 1u || below > 2u)
        return 0;
    if (below == 2u && !folder_allowed(part[first], bytes[first]))
        return 0;
    return file_allowed(part[parts - 1u], bytes[parts - 1u], below == 1u);
}

FxResult z63_svc_card_write_ready(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
        fx_card_port_boot_aborted() || fx_z63_port_media_removed())
        return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted())
        return FX_TIMEOUT;
    return fx_z63_item51_record_busy() ? FX_BUSY : FX_OK;
}

static int exists(const char *path)
{
    const int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0)
        return 0;
    /* A handle that does not close still holds the file: not ours to replace. */
    return fx_card_boot_close(0, fd) ? -1 : 1;
}

int32_t z63_svc_card_write_open(const char *path, uint32_t flags)
{
    if ((flags != CREATE_NEW && flags != CREATE_REPLACE) ||
        !z63_svc_card_write_allowed(path, PATH_MAX_BYTES) || z63_svc_card_write_ready() != FX_OK)
        return -1;
    const int old = exists(path);
    if (old < 0 || (old && flags == CREATE_NEW))
        return -1;
    /* Overwriting in place kept the new data in the file service only: it was
     * gone after a power cycle (see save_diag.h). So the old entry is removed
     * and a new one made, as the camera does. */
    if (old && fx_z63_journal_native_remove(path) != 0u)
        return -1;
    return fx_z63_journal_native_open(path, STOCK_CREATE, FX_Z63_WRITE_ATTR);
}

uint32_t z63_svc_card_write_bytes(int32_t fd, const void *data, uint32_t bytes, uint32_t *done)
{
    return fx_z63_journal_native_write(fd, data, bytes, done, 0);
}

uint32_t z63_svc_card_write_rename(const char *from, const char *to)
{
    if (!z63_svc_card_write_allowed(from, PATH_MAX_BYTES) ||
        !z63_svc_card_write_allowed(to, PATH_MAX_BYTES) ||
        z63_svc_card_write_ready() != FX_OK || exists(to) != 0)
        return UINT32_MAX;
    return fx_z63_pixel_card_rename(from, to);
}
