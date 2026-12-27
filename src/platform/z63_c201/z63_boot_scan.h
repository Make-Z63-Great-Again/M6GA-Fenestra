#ifndef FX_Z63_BOOT_SCAN_H
#define FX_Z63_BOOT_SCAN_H

#include "../common/port_card_dma.h"
#include "fenestra_load_sequence.h"

enum { Z63_SCAN_SMALL = 32u, Z63_SCAN_SECTORS = 256u, Z63_SCAN_BYTES = Z63_SCAN_SECTORS * 512u };
typedef struct {
    uint8_t *buffer;
    uint64_t first, ticks, io_ticks;
    uint32_t volume, count, reads, hits, sectors, capacity, views;
} FxZ63RootScan;
typedef uint32_t (*FxZ63SectorRead)(uint32_t, uint64_t, uint32_t, void *);

/* The read-only parent loop consumes these entries before requesting another
 * sector. Primary entries and end markers stay on the stock cache path. */
static inline const uint8_t *fx_z63_scan_view(FxZ63RootScan *scan, uint64_t sector) {
    uint64_t offset = sector - scan->first;
    if (!scan->buffer || offset >= scan->count) return 0;
    const uint8_t *data = scan->buffer + offset * 512u;
    for (unsigned i = 0; i < 512u; i += 32u)
        if (!data[i] || data[i] == 0x85u) return 0;
    ++scan->hits;
    ++scan->views;
    return data;
}

/* Only the stock resolver follows the FAT. Never predict the next cluster. */
static inline uint32_t fx_z63_scan_sector(FxZ63RootScan *scan, FxZ63SectorRead read_sectors,
        uint64_t sector, void *dst, uint64_t heap, uint64_t end, uint32_t spc) {
    if (sector - scan->first < scan->count) {
        ++scan->hits;
    } else {
        uint32_t n = 1u;
        if (scan->buffer && scan->capacity && scan->reads && sector >= heap && sector < end &&
            spc && !(spc & (spc - 1u))) {
            n = spc - (uint32_t)((sector - heap) & (spc - 1u));
            /* Keep short probes small. Only a sustained scan earns a full cluster. */
            if (n > scan->capacity) n = scan->capacity;
            if (scan->reads == 1u && n > 3u) n = 3u;
            if (scan->reads == 2u && n > Z63_SCAN_SMALL) n = Z63_SCAN_SMALL;
            if (n > end - sector) n = 1u;
        }
        ++scan->reads;
        scan->sectors += n;
        scan->count = 0u;
        /* The common one-sector root keeps its original read and destination. */
        uint64_t start = fx_load_ticks_now();
        if (n > 1u) fx_port_dma_sync_buf(scan->buffer, n * 512u);
        uint32_t rc = read_sectors(scan->volume, sector, n, n == 1u ? dst : scan->buffer);
        if (n > 1u) fx_port_dma_sync_buf(scan->buffer, n * 512u);
        scan->io_ticks += fx_load_ticks_now() - start;
        if (rc || n == 1u) return rc;
        if (fx_port_media_removed()) return UINT32_C(0x80005011);
        scan->first = sector;
        scan->count = n;
    }
    fx_memcpy(dst, scan->buffer + (sector - scan->first) * 512u, 512u);
    return 0u;
}
#endif
