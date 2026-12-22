#ifndef FENESTRA_Z63_SDK_FILE_H
#define FENESTRA_Z63_SDK_FILE_H

#include "fenestra_platform.h"
#include "fenestra_weak.h"

/*
 * z63.file SDK service: read/list strictly below A:\FENESTRA\. Only
 * relative names are accepted; they resolve below A:\FENESTRA\ inside the
 * shared card.files provider, which also rejects "..", control characters
 * and wildcards. Drive-qualified or rooted names (B:, A:\DCIM\.., \x) are
 * refused here so no path can leave the FENESTRA subtree. Every call is
 * APP_READY-gated in sdk.c: no card I/O before APP_READY.
 */

/* Returns 1 when name is a plain relative path below A:\FENESTRA\. Weak: a
 * build that links sdk.c without this object fails closed in sdk.c. */
FX_WEAK_DECL(int, z63_svc_file_path_allowed,
             (const char *name, uint32_t name_bytes));

#endif
