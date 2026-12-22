/* Forced into every Port source of the hot-resume fixture: the Port's own
 * variables go into two sections of their own, so that the production image
 * reset can run on them natively. */
#pragma clang section bss = "port_bss" data = "port_data"
