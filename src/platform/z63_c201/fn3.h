/* Port entry points for the Fn3 plugin callback. All policy and layout live
 * in M6GA-Plugins dev-fn3; only the report blob and its state slot stay here. */
#ifndef FENESTRA_Z63_FN3_H
#define FENESTRA_Z63_FN3_H

#include "port.h"
#include "save_diag.h"

void fx_z63_fn3_boot(FxZ63PortState *port);
void fx_z63_fn3_restore(FxZ63PortState *port);
const FxZ63SaveDiag *fx_z63_fn3_save_diag(void);

#endif
