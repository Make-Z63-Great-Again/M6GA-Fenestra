#ifndef FENESTRA_Z63_MODULE_H
#define FENESTRA_Z63_MODULE_H
/* Z6III C2.01 Port services for native resident (.wlm v4) modules.
 *
 * Resolve each name through FxNativeBootstrap.resolve() and call the returned
 * FX_BIND_FUNCTION address directly (AAPCS64, integer/pointer arguments in
 * x0..x7). All of them are FX_SDK_NATIVE: EL0 service workers never see them.
 * `owner` is FxNativeBootstrap.owner; the Port only accepts the owner of a
 * resident that is loaded and running.
 *
 * "z63.code.patch"   int64_t (uint64_t owner, uint64_t address, const uint32_t *words,
 *                             uint64_t count, const uint32_t *expected, uint64_t flags)
 *     Writes `count` (1..16) aligned instruction words inside one 64-byte line,
 *     each with one 32-bit store through the DDR identity view, then cleans
 *     the data cache and invalidates the instruction cache.
 *     - Application text [0x40200000, 0x41680000): the original words are
 *       recorded and written back when the module stops or faults (only words
 *       that still hold our value). Port route sites and other owners' words
 *       are refused.
 *     - Cave pages [0x416f6000, 0x41800000) with FX_Z63_PATCH_KEEP: the page is
 *       claimed by the owner and never written back, because firmware tasks
 *       may still be executing code there after the branch into it is undone.
 *       After the owner stops, the page stays claimed until reboot.
 *     `expected` (may be NULL) must equal the current words, else FX_STALE.
 *     Patching a word the owner already holds is FX_STALE if it no longer
 *     holds the owner's last value.
 *     Returns FX_OK or a negative FxResult.
 * "z63.code.release" int64_t (uint64_t owner)       write back all of owner's words now
 * "z63.module.rows"  int64_t (uint64_t owner, FxZ63ModuleRows *rows)
 *     Shows up to four rows on the module's own page, which Fenestra >
 *     External modules lists under the module's title (abi 2; an abi 1
 *     structure has no title and is listed as "模块 <n>"). Give a module at
 *     least two rows: Nikon's list draws a page of two rows (one row plus
 *     Back) one row too low. Up to
 *     FX_Z63_MODULE_ROW_OWNERS modules may each register rows; they are shown
 *     in registration order, at most FX_Z63_MODULE_ROWS_TOTAL in all.
 *     Calling it again replaces the owner's structure. FX_BUDGET when every
 *     slot is taken. The structure stays owned by the module and must live as
 *     long as the module image.
 * "z63.ui.ready"     uint64_t (void)
 *     1 once the camera UI is up (after APP_READY: Setup page, fonts and text
 *     attributes exist and the Port's own font has been chosen). From then on
 *     a module may change UI tables; the Port's menu install, which may run
 *     later on first open, accepts layout headers a module has replaced.
 *
 * Firmware functions at their C2.01 addresses, under the same names and ABIs
 * the z63-c202 profile uses: rtos.task.create/resume/delay/status,
 * camera.card.write/seek64/directory.open/next/close, rtos.mmu.*,
 * rtos.mmu.context.*, rtos.spinlock.*, and the table "rtos.mmu.context".
 * Card paths go through Port wrappers:
 *  - "camera.card.open": flags 0 opens any file read-only; flags 0x101 (write,
 *    create) or 0x301 (write, create, truncate) only A:\FENESTRA\<name> or
 *    A:\FENESTRA\<folder>\<name>, never the PORTS, PLUGINS, FONTS, MODELS or
 *    NVM folders, *.BIN, *.WLM, S_*, B_*, P_* or GATE.CFG.
 *  - "camera.card.remove" (path) / "camera.card.rename" (from, to): any A:\ or
 *    B:\ path outside A:\FENESTRA, and inside it only what open may write.
 *  Segments must not be empty, ".", "..", start with ' ' or end in '.' / ' ';
 *  at most 8 segments and 96 characters after the drive. A refused call
 *  returns -1 (open) or 0xffffffff (remove, rename).
 */
#include <stdatomic.h>
#include <stdint.h>

#define FX_Z63_PATCH_KEEP 1u
#define FX_Z63_PATCH_MAX_WORDS 16u

#define FX_Z63_MODULE_ROWS_ABI 2u      /* 1: the same without title */
#define FX_Z63_MODULE_ROWS_MAX 4u      /* per module */
#define FX_Z63_MODULE_ROW_OWNERS 6u
#define FX_Z63_MODULE_ROWS_TOTAL 16u
#define FX_Z63_MODULE_ROW_CHARS 40u
#define FX_Z63_MODULE_TITLE_CHARS 16u
typedef struct {
    uint32_t abi, count;            /* FX_Z63_MODULE_ROWS_ABI; rows used, 1..4 */
    _Atomic uint32_t seq;           /* odd while the module rewrites text */
    uint32_t reserved;
    uint16_t text[FX_Z63_MODULE_ROWS_MAX][FX_Z63_MODULE_ROW_CHARS]; /* UTF-16, NUL-terminated */
    _Atomic uint32_t presses[FX_Z63_MODULE_ROWS_MAX];               /* +1 per OK on the row */
    uint16_t title[FX_Z63_MODULE_TITLE_CHARS];  /* abi 2: UTF-16 page title, NUL-terminated */
} FxZ63ModuleRows;
#endif
