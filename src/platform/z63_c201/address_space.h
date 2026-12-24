#ifndef FX_Z63_C201_ADDRESS_SPACE_H
#define FX_Z63_C201_ADDRESS_SPACE_H
#include "fenestra.h"
#define FX_Z63_TABLES 64u
#define FX_Z63_BLOCK ((uintptr_t)1u<<21) /* covered by one leaf table */
#define FX_Z63_MAP_READ 1u
#define FX_Z63_MAP_WRITE 2u
#define FX_Z63_MAP_EXECUTE 4u
#define FX_Z63_MAP_USER 8u
/* Owned, translated 39-bit lower VA view. No imported native PTEs and no
 * allocation or publication here. Build before use; never edit active tables.
 * Table RAM must remain EL1-only; each mapped page must pass the platform's
 * original-translation/ownership probe (physical page, zero on failure) before construction. */
typedef struct {
    uint64_t (*tables)[512];uint32_t used,capacity,sealed,reserved;
    void *context;uintptr_t (*owned_mapping)(void *,uintptr_t,uint32_t);
} FxZ63AddressSpace;
FxResult fx_z63_space_init(FxZ63AddressSpace *,void *tables,uint32_t capacity,
                         void *context,uintptr_t (*probe)(void *,uintptr_t,uint32_t));
FxResult fx_z63_space_map(FxZ63AddressSpace *,uintptr_t,uint32_t bytes,uint32_t flags);
/* Point one 2 MiB block at a finished leaf table owned by another sealed view.
 * The block must hold nothing private to this view. */
FxResult fx_z63_space_link(FxZ63AddressSpace *,uintptr_t block,uintptr_t table);
/* The leaf table of one block in a sealed view, for fx_z63_space_link. */
FxResult fx_z63_space_leaf_table(FxZ63AddressSpace *,uintptr_t block,uintptr_t *table);
FxResult fx_z63_space_seal(FxZ63AddressSpace *,uintptr_t *root);
/* Pages lent to a sealed user view for a while. The one exception to "never
 * edit": the caller runs on original tables, the view is not active, and it is
 * entered with a full local TLB invalidate. A 2 MiB block whose leaf table this
 * view does not own gets one from `tables`, a copy if there was one; the entry
 * before comes back with the last page of all. Identity-mapped, user
 * read/write, never executable. A refused request changes nothing. */
#define FX_Z63_LOAN_BLOCKS 8u
typedef struct {
    void *memory;uint64_t (*tables)[512];uint32_t blocks,pages;
    struct {uint64_t *entry,before;} block[FX_Z63_LOAN_BLOCKS];
} FxZ63SpaceLoan;
FxResult fx_z63_space_lend(FxZ63AddressSpace *,FxZ63SpaceLoan *,uintptr_t begin,uint32_t bytes,
                         void *context,uintptr_t (*probe)(void *,uintptr_t,uint32_t));
FxResult fx_z63_space_unlend(FxZ63AddressSpace *,FxZ63SpaceLoan *,uintptr_t begin,uint32_t bytes);
#endif
