#include "services.h"
#include "platform_port_profile.h"
#include "core/power_status.h"
#include <stdlib.h>

/* No AF menu operation may access storage. */
int power_status_refuses(uint32_t kind) { (void)kind; abort(); }
int32_t test_card_open(const char *p, uint32_t f, uint32_t a) { (void)p; (void)f; (void)a; abort(); }
uint32_t test_card_read(int32_t fd, void *p, uint32_t n, uint32_t *d) {
    (void)fd; (void)p; (void)n; (void)d; abort();
}
uint32_t test_card_write(int32_t fd, const void *p, uint32_t n, uint32_t *d, void *x) {
    (void)fd; (void)p; (void)n; (void)d; (void)x; abort();
}
uint32_t test_card_close(int32_t fd) { (void)fd; abort(); }
uint32_t test_card_unlink(const char *p) { (void)p; abort(); }
uint32_t test_card_rename(const char *a, const char *b) { (void)a; (void)b; abort(); }

/* The dispatcher also references unrelated devices. */
#define fx_z63_af_overlay_service unused_af_stub
#define fx_z63_menu_clear_page_overrides unused_override_stub
#include "z63_extra_service_stubs.h"
#undef fx_z63_menu_clear_page_overrides
#undef fx_z63_af_overlay_service
#define UNUSED_SERVICE(n) const FxZ63ModuleService fx_z63_##n##_service = {0}
UNUSED_SERVICE(language); UNUSED_SERVICE(grid); UNUSED_SERVICE(shutter_sound);
UNUSED_SERVICE(orientation); UNUSED_SERVICE(power_status); UNUSED_SERVICE(highlight);
UNUSED_SERVICE(prefer); UNUSED_SERVICE(ui_theme); UNUSED_SERVICE(record_sound);
UNUSED_SERVICE(photo_finish); UNUSED_SERVICE(photo_log); UNUSED_SERVICE(stabilizer);
UNUSED_SERVICE(h265_rate); UNUSED_SERVICE(prores_grade); UNUSED_SERVICE(module_memory);
void fx_z63_stabilizer_tick(void) {}
void fx_z63_grid_tick(void) {}
void fx_z63_shutter_tick(void) {}
void fx_z63_rewrite_tick(void) {}
void fx_z63_rewrite_shutdown(void) {}
void fx_z63_stabilizer_layer(const void *p) { (void)p; }
