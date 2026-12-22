/* A small camera for the interface theme's host tests; the real file is made from the firmware by the Port build. */
#include <stdint.h>
extern uint32_t theme_test_crc[4];
#define THEME_ICON_CRC theme_test_crc[0]
#define THEME_COLOUR_CRC theme_test_crc[1]
#define THEME_GRADIENT_CRC theme_test_crc[2]
#define THEME_FONT_CRC theme_test_crc[3]
#define THEME_SCREENS 2u
#define THEME_PLACES 3u
static const struct { uint32_t at; uint32_t elements; } theme_screen[THEME_SCREENS] = {{0x43100000u, 4u}, {0x43200000u, 2u}};
static const struct { uint16_t at, screen; } theme_place[THEME_PLACES] = {{10u, 0u}, {20u, 1u}, {30u, 0u}};
