#ifndef FENESTRA_Z63_SDK_CARD_WRITE_H
#define FENESTRA_Z63_SDK_CARD_WRITE_H

#include "fenestra_platform.h"
#include "fenestra_weak.h"

/* The writing half of card.files on the Z6III C2.01.
 *
 * Where a module may write: A:\FENESTRA\<name> or A:\FENESTRA\<folder>\<name>,
 * the folder must exist. Refused: the PORTS, PLUGINS, FONTS, MODELS and NVM
 * folders; *.BIN and *.WLM; S_*, B_* and P_* (startup journal, crash flag,
 * Port); and the files the Port itself keeps (GATE.CFG, LUT.CFG, ...). */

/* name: absolute or relative to A:\FENESTRA\, '/' or '\'. */
FX_WEAK_DECL(int, z63_svc_card_write_allowed, (const char *name, uint32_t name_bytes));
/* FX_OK when the card may be written now: after APP_READY, card present, no
 * movie being recorded (FX_BUSY; nothing was done, repeat later). */
FX_WEAK_DECL(FxResult, z63_svc_card_write_ready, (void));
/* Native ABIs behind camera.card.open, .write and .rename; open and rename
 * check the rules again. flags: 0x101 new file only, 0x301 replace the file. */
FX_WEAK_DECL(int32_t, z63_svc_card_write_open, (const char *path, uint32_t flags));
FX_WEAK_DECL(uint32_t, z63_svc_card_write_bytes, (int32_t fd, const void *data, uint32_t bytes, uint32_t *done));
FX_WEAK_DECL(uint32_t, z63_svc_card_write_rename, (const char *from, const char *to));

#endif
