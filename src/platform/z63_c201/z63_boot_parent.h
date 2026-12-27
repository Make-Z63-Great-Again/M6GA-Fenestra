#ifndef FX_Z63_BOOT_PARENT_H
#define FX_Z63_BOOT_PARENT_H

#include "../common/port_boot_parent.h"
#include "fenestra_memory.h"

typedef uint32_t (*FxZ63ParentLookup)(uint32_t, const char *, uint32_t, uint32_t, void *, uint64_t *, uint64_t *);

static inline int fx_z63_parent_name(const char *name) {
    static const char folder[] = "FENESTRA";
    for (unsigned i = 0; i < sizeof(folder); ++i)
        if (name[i] != folder[i]) return 0;
    return 1;
}

/* The parent-only call returns a cluster and a zero-initialized 72-byte directory
 * cursor. File handles, leaf matches and missing-file results are never reused. */
static inline uint32_t fx_z63_resolve_parent(FxBootParent *p, uint32_t serial, uint64_t now, uint64_t hz,
                                             FxZ63ParentLookup lookup, uint32_t volume, const char *name,
                                             uint32_t attr, uint32_t create, void *file,
                                             uint64_t *cluster, uint64_t *cursor) {
    uint32_t request = p->request;
    if (!request || request > FX_PARENT_NVM + p->replay_limit || volume > 1u || attr != 16u || create || file ||
        !cluster || (uintptr_t)cursor != (uintptr_t)cluster + sizeof(*cluster) || !hz)
        return lookup(volume, name, attr, create, file, cluster, cursor);
    if (p->cluster && p->volume == volume && request == p->previous + 1u &&
        serial == p->serial + 1u && now - p->stamp < 2u * hz) {
        *cluster = p->cluster;
        fx_memcpy(cursor, p->cursor, sizeof(p->cursor));
        p->previous = request;
        p->serial = serial;
        ++p->hits;
        return 0u;
    }
    p->cluster = 0u;
    ++p->lookups;
    uint32_t rc = lookup(volume, name, attr, create, file, cluster, cursor);
    if (!rc && request != FX_PARENT_NVM && *cluster >= 2u && *cluster < UINT32_C(0xfffffff7) &&
        cursor[7] == 1u && cursor[6]) {
        p->cluster = *cluster;
        fx_memcpy(p->cursor, cursor, sizeof(p->cursor));
        p->previous = request;
        p->serial = serial;
        p->volume = volume;
        p->stamp = now;
    }
    return rc;
}
#endif
