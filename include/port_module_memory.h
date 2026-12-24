/* "module.memory" version 1: working memory for a job, lent to a module while it works. A service a Port offers to
 * portable modules.
 *
 * A module's own memory is part of its image and stays taken as long as the module is switched on. Memory borrowed
 * here is taken only until it is returned. The Port lends only what the camera can spare: RESERVE bytes stay free, and
 * the largest free piece stays at least RESERVE_PIECE. What QUERY reports can be gone a moment later; a refused BORROW
 * (FX_BUDGET) is normal and the module has to cope.
 *
 * Borrowed memory is zeroed, readable and writable but not executable, and the module's alone. "card.files" reads and
 * writes it like the module's own image. Everything still borrowed goes back when the module stops, faults or closes
 * the binding; it must not touch the memory after that. */
#ifndef PORT_MODULE_MEMORY_H
#define PORT_MODULE_MEMORY_H
#include <stdint.h>

#define PORT_MEMORY_SERVICE "module.memory"
#define PORT_MEMORY_VERSION 1u

enum {
    PORT_MEMORY_QUERY = 1u,     /* no data            -> PortMemoryInfo in the reply's data */
    PORT_MEMORY_BORROW,         /* PortMemoryRequest  -> value[0] address, value[1] bytes; FX_BUDGET: not now */
    PORT_MEMORY_RETURN          /* PortMemoryReturn */
};
#define PORT_MEMORY_PAGE 4096u              /* pieces are whole pages */
#define PORT_MEMORY_PIECE_MAX (8u << 20)
#define PORT_MEMORY_PIECES 48u              /* per module */
#define PORT_MEMORY_RESERVE (2u << 20)
#define PORT_MEMORY_RESERVE_PIECE (1u << 20)

typedef struct {
    uint32_t abi, bytes;        /* 1, sizeof(PortMemoryInfo) */
    uint32_t lendable;          /* what may be borrowed now in all */
    uint32_t largest;           /* and in one piece at the most */
    uint32_t lent;              /* what this module has */
    uint32_t pieces;            /* in so many pieces */
    uint32_t refused;           /* requests refused to any module since the camera was switched on */
    uint32_t reserved;
} PortMemoryInfo;
typedef struct { uint32_t bytes, reserved; } PortMemoryRequest;     /* rounded up to whole pages */
typedef struct { uint64_t address; } PortMemoryReturn;

_Static_assert(sizeof(PortMemoryInfo) == 32u, "module.memory info");
_Static_assert(sizeof(PortMemoryRequest) == 8u && sizeof(PortMemoryReturn) == 8u, "module.memory requests");
#endif
