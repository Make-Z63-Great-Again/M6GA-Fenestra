/* The Z6III C2.01 autofocus' subject table, as far as the two services need it. Read only. */
#ifndef FENESTRA_Z63_AF_FIRMWARE_H
#define FENESTRA_Z63_AF_FIRMWARE_H
#include "firmware.h"

/* 26 places of 0x50 bytes. 0x40ff14d4 takes the first free one for a new subject and writes the frame number and the
 * time into it; 0x410fb998 and 0x411024dc read them the same way. */
enum { AF_SUBJECTS = 26, AF_SUBJECT_BYTES = 0x50, AF_COUNT_AT = 0x840, AF_VALID = 2, AF_ROLE_NONE = 0, AF_ROLE_CHOSEN = 2,
       AF_S_PART = 0x20, AF_S_BLOCKED = 0x2e, AF_S_ID = 0x30, AF_S_ROLE = 0x34, AF_S_KIND = 0x3c, AF_S_STATE = 0x54, AF_S_BIRTH = 0x60 };
#define AF_CURRENT UINT64_C(0xa04b862f4)                /* {2: there is one, its id}; written at 0x410f4528 and beside */

static inline uint64_t af_pointer(uint64_t at)
{
    const volatile uint8_t *p = fw_view(at, 8u);
    return p ? *(const volatile uint64_t *)(const volatile void *)p : 0u;
}
static inline uint32_t af_word(const volatile uint8_t *p, uint32_t at) { return *(const volatile uint32_t *)(const volatile void *)(p + at); }
/* The first bytes of a place belong to the table's head: the fields of place i are at i * 0x50 + AF_S_... */
static inline const volatile uint8_t *af_subjects(uint64_t table) { return fw_view(table, AF_COUNT_AT + 8u); }
static inline uint64_t af_birth(const volatile uint8_t *place)
{ return *(const volatile uint64_t *)(const volatile void *)(place + AF_S_BIRTH); }
#endif
