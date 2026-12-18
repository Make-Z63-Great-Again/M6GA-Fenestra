#ifndef FENESTRA_Z63_R3D_NE_H
#define FENESTRA_Z63_R3D_NE_H

/* Read-only view of the native Z63-Ultra R3D NE sites (73f9c74). */
enum {
    FX_Z63_R3D_FOREIGN = -1, /* a site word is not the stock word */
    FX_Z63_R3D_STOCK = 0,    /* 25 stock words, W2 cave empty */
    FX_Z63_R3D_CAVE = 1,     /* stock sites but the W2 cave is occupied */
};

int fx_z63_r3d_ne_state(void);

#endif
