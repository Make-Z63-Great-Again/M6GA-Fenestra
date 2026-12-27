#ifndef FX_Z63_BOOT_SCAN_H
#define FX_Z63_BOOT_SCAN_H

#include "../common/port_card_dma.h"

enum { Z63_SCAN_SECTORS = 32u, Z63_SCAN_BYTES = Z63_SCAN_SECTORS * 512u };
typedef struct {
    uint8_t *buffer;
    uint64_t first, ticks;
    uint32_t volume, count, reads, hits, sectors;
} FxZ63RootScan;
typedef uint32_t (*FxZ63SectorRead)(uint32_t, uint64_t, uint32_t, void *);

/* Only the stock resolver follows the FAT. Never predict the next cluster. */
static inline uint32_t fx_z63_scan_sector(FxZ63RootScan *scan, FxZ63SectorRead read_sectors,
        uint64_t sector, void *dst, uint64_t heap, uint64_t end, uint32_t spc) {
    if (sector - scan->first < scan->count) {
        ++scan->hits;
    } else {
        uint32_t n = 1u;
        if (scan->buffer && scan->reads && sector >= heap && sector < end && spc && !(spc & (spc - 1u))) {
            n = spc - (uint32_t)((sector - heap) & (spc - 1u));
            uint32_t limit = scan->reads == 1u ? 3u : Z63_SCAN_SECTORS;
            if (n > limit) n = limit;
            if (n > end - sector) n = 1u;
        }
        ++scan->reads;
        scan->sectors += n;
        scan->count = 0u;
        /* The common one-sector root keeps its original read and destination. */
        if (n == 1u) return read_sectors(scan->volume, sector, 1u, dst);
        fx_port_dma_sync_buf(scan->buffer, n * 512u);
        uint32_t rc = read_sectors(scan->volume, sector, n, scan->buffer);
        fx_port_dma_sync_buf(scan->buffer, n * 512u);
        if (rc) return rc;
        if (fx_port_media_removed()) return UINT32_C(0x80005011);
        scan->first = sector;
        scan->count = n;
    }
    fx_memcpy(dst, scan->buffer + (sector - scan->first) * 512u, 512u);
    return 0u;
}
#endif
