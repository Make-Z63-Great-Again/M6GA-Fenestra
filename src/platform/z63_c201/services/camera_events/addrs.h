/* Verified Z6III C2.01 observation sites for camera.events. */
#ifndef FENESTRA_Z63_CAMERA_EVENTS_ADDRS_H
#define FENESTRA_Z63_CAMERA_EVENTS_ADDRS_H

#ifdef __ASSEMBLER__
#define EV_U64(x) x
#else
#include <stdint.h>
#define EV_U64(x) UINT64_C(x)
#endif

#define EV_OPEN_BL        EV_U64(0x402e621c)
#define EV_OPEN_TARGET    EV_U64(0x40905b48)
#define EV_CREATE_BL      EV_U64(0x402e66cc)
#define EV_CREATE_TARGET  EV_U64(0x40905de0)
#define EV_CLOSE_BL       EV_U64(0x402e6268)
#define EV_CLOSE_TARGET   EV_U64(0x409072ec)
#define EV_WRITE_BL       EV_U64(0x402e2684)
#define EV_WRITE_TARGET   EV_U64(0x402e63b0)
#define EV_SHUTTER_SITE   EV_U64(0x403f8dd4)
#define EV_SHUTTER_RESUME EV_U64(0x403f8dd8)
#define EV_REQ0_BL        EV_U64(0x40836b14)
#define EV_REQ1_BL        EV_U64(0x40385388)
#define EV_REQ2_BL        EV_U64(0x4085e938)
#define EV_REQ_TARGET     EV_U64(0x40f8e66c)
#define EV_PRECAP_BL      EV_U64(0x40f9701c)
#define EV_PRECAP_TARGET  EV_U64(0x40f65f34)
#define EV_DSID_RET_SITE  EV_U64(0x410df470)
#define EV_DSID_RET_RESUME EV_U64(0x410df474)

#endif
