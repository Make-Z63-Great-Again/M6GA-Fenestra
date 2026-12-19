#ifndef FENESTRA_SAFE_MODE_H
#define FENESTRA_SAFE_MODE_H
/* Platform supplies a debounced early boot key sample. Return non-zero while
 * the designated key is held during the first card-port attach. */
int fx_card_boot_safe_key_held(void);
#endif
