/* camera.power.status with a made-up power record: supply kinds, floors of several modules, what is refused. */
#include "z63_other_services.h"
#include "port_power_status.h"
#include <stdio.h>
#include <string.h>

int fx_z63_power_refuses_file(const char *path);
int fx_z63_power_refuses_settings(void);
int fx_z63_card_write_power_ok(void);

static uint32_t rec[35];
static int mapped = 1;
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes);
uint64_t fx_test_ticks(void);
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    (void)at;
    return mapped && bytes <= sizeof(rec) ? (const volatile uint8_t *)rec : 0;
}
uint64_t fx_test_ticks(void) { return 0u; }
/* The other rows of the service table; not used here. */
const FxZ63ModuleService fx_z63_h265_rate_service = {0}, fx_z63_prores_grade_service = {0};
const FxZ63ModuleService fx_z63_ui_theme_service = {0}, fx_z63_highlight_service = {0};

static unsigned checks, failed;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static FxPlatformOwner owner;
static FxResult answer;
static PortPowerInfo info;
static uint32_t answer_bytes;
static FxResult call(uint64_t token, uint32_t op, const void *data, uint32_t bytes)
{
    FxServiceRequest q; FxServiceReply a;
    memset(&q, 0, sizeof(q)); memset(&a, 0x5a, sizeof(a)); memset(&info, 0, sizeof(info));
    q.arg[2] = op; q.bytes = bytes;
    if (bytes) memcpy(q.data, data, bytes);
    answer = fx_z63_module_service(FX_Z63_POWER_STATUS, FX_RESOURCE_CALL, &owner, token, 1, &q, &a);
    answer_bytes = a.bytes;
    if (answer == FX_OK) memcpy(&info, a.data, sizeof(info));
    return answer;
}
static FxResult resource(uint32_t op, uint64_t token, int allowed)
{
    return fx_z63_module_service(FX_Z63_POWER_STATUS, op, &owner, token, allowed, 0, 0);
}
static FxResult set_floor(uint64_t token, uint32_t percent)
{
    const PortPowerFloor f = {percent, 0u};
    return call(token, PORT_POWER_FLOOR, &f, sizeof(f));
}
/* the battery in the camera */
static void body(uint32_t percent, uint32_t level)
{
    memset(rec, 0, sizeof(rec));
    rec[0] = 1u; rec[1] = 1u; rec[0x34 / 4] = percent; rec[0x20 / 4] = level;
}
static void expect(uint32_t source, uint32_t percent)
{
    CHECK(call(1u, PORT_POWER_READ, 0, 0u) == FX_OK && info.source == source && info.percent == percent);
}

int main(void)
{
    body(64u, 1u);
    CHECK(resource(FX_RESOURCE_ATTACH, 1u, 0) == FX_INTERRUPTED);
    CHECK(call(1u, PORT_POWER_READ, 0, 0u) == FX_STALE);
    CHECK(resource(FX_RESOURCE_ATTACH, 1u, 1) == FX_OK && resource(FX_RESOURCE_ATTACH, 2u, 1) == FX_OK);

    expect(PORT_POWER_BATTERY, 64u);
    CHECK(info.abi == 1u && info.bytes == sizeof(info) && answer_bytes == sizeof(info) && !info.flags && !info.floor);

    /* bad requests */
    uint32_t bad[2] = {20u, 1u};
    CHECK(call(1u, PORT_POWER_FLOOR, bad, 8u) == FX_ARGUMENT);
    CHECK(call(1u, PORT_POWER_FLOOR, bad, 4u) == FX_ARGUMENT);
    CHECK(set_floor(1u, 51u) == FX_ARGUMENT);
    CHECK(call(1u, PORT_POWER_READ, bad, 4u) == FX_ARGUMENT);
    CHECK(call(1u, 0u, 0, 0u) == FX_ARGUMENT && call(1u, 3u, 0, 0u) == FX_ARGUMENT);

    /* without a floor nothing is held, however low */
    body(3u, 5u);
    CHECK(!fx_z63_power_refuses_file("A:\\DCIM\\100NZ6_3\\DSC_0001.NEF") && !fx_z63_power_refuses_settings());
    CHECK(call(1u, PORT_POWER_READ, 0, 0u) == FX_OK && info.flags == PORT_POWER_EXHAUSTED && !info.refused);
    CHECK(!fx_z63_card_write_power_ok());

    /* a floor holds photo and movie folders only */
    body(20u, 3u);
    CHECK(set_floor(1u, 20u) == FX_OK && info.floor == 20u && !info.flags);
    CHECK(!fx_z63_power_refuses_file("A:\\DCIM\\X.NEF"));
    body(19u, 4u);
    CHECK(call(2u, PORT_POWER_READ, 0, 0u) == FX_OK && info.flags == PORT_POWER_HOLD_FILES && info.floor == 20u);
    CHECK(fx_z63_power_refuses_file("A:\\DCIM\\X.NEF") && fx_z63_power_refuses_file("B:\\DCIM\\X.GCS"));
    CHECK(!fx_z63_power_refuses_file("A:\\FENESTRA\\BOOTREC.TXT") && !fx_z63_power_refuses_file("a:\\fenestra\\GATE.NEW"));
    CHECK(fx_z63_power_refuses_file("A:\\FENESTRA2\\X") && fx_z63_power_refuses_file("A:\\FENE"));
    CHECK(!fx_z63_power_refuses_settings() && fx_z63_card_write_power_ok());
    CHECK(call(1u, PORT_POWER_READ, 0, 0u) == FX_OK && info.refused == 4u);

    /* empty: settings too */
    body(4u, 5u);
    CHECK(fx_z63_power_refuses_settings());
    CHECK(call(1u, PORT_POWER_READ, 0, 0u) == FX_OK &&
          info.flags == (PORT_POWER_EXHAUSTED | PORT_POWER_HOLD_FILES | PORT_POWER_HOLD_SETTINGS) && info.refused == 5u);

    /* the highest floor counts; a module that stops takes its own along */
    body(25u, 2u);
    CHECK(!fx_z63_power_refuses_file("A:\\DCIM\\X"));
    CHECK(set_floor(2u, 30u) == FX_OK && info.floor == 30u && fx_z63_power_refuses_file("A:\\DCIM\\X"));
    CHECK(resource(FX_RESOURCE_PANIC, 2u, 0) == FX_OK && !fx_z63_power_refuses_file("A:\\DCIM\\X"));
    CHECK(call(2u, PORT_POWER_READ, 0, 0u) == FX_STALE);
    CHECK(call(1u, PORT_POWER_READ, 0, 0u) == FX_OK && info.floor == 20u);

    /* supplies that say nothing about a battery never hold */
    body(2u, 5u); rec[1] = 3u; expect(PORT_POWER_EXTERNAL, PORT_POWER_NO_PERCENT);
    CHECK(!info.flags && !fx_z63_power_refuses_file("A:\\DCIM\\X") && fx_z63_card_write_power_ok());
    rec[1] = 4u; expect(PORT_POWER_EXTERNAL, PORT_POWER_NO_PERCENT);
    rec[1] = 5u; expect(PORT_POWER_UNKNOWN, PORT_POWER_NO_PERCENT);
    rec[1] = 8u; expect(PORT_POWER_UNKNOWN, PORT_POWER_NO_PERCENT);
    body(2u, 5u); rec[0] = 0u; expect(PORT_POWER_UNKNOWN, PORT_POWER_NO_PERCENT);
    CHECK(!fx_z63_power_refuses_file("A:\\DCIM\\X"));
    body(101u, 1u); expect(PORT_POWER_UNKNOWN, PORT_POWER_NO_PERCENT);
    body(50u, 7u); expect(PORT_POWER_UNKNOWN, PORT_POWER_NO_PERCENT);
    mapped = 0; expect(PORT_POWER_UNKNOWN, PORT_POWER_NO_PERCENT); mapped = 1;

    /* the grip: two bays, an adapter in one of them, one bay only */
    body(0u, 0u); rec[1] = 2u; rec[0x5c / 4] = 30u; rec[0x84 / 4] = 70u; expect(PORT_POWER_BATTERY, 30u);
    rec[0x6c / 4] = 1u; expect(PORT_POWER_BATTERY, 70u);
    rec[0x6c / 4] = 2u; expect(PORT_POWER_EXTERNAL, PORT_POWER_NO_PERCENT);
    rec[1] = 7u; expect(PORT_POWER_BATTERY, 70u);
    rec[0x44 / 4] = 1u; rec[0x5c / 4] = 90u; expect(PORT_POWER_BATTERY, 90u);
    rec[0x44 / 4] = 2u; expect(PORT_POWER_EXTERNAL, PORT_POWER_NO_PERCENT);
    rec[1] = 6u; expect(PORT_POWER_UNKNOWN, PORT_POWER_NO_PERCENT);
    rec[0x40 / 4] = 1u; expect(PORT_POWER_BATTERY, 90u);
    /* the level of the cell in use decides on "empty" */
    rec[0x20 / 4] = 5u; rec[0x48 / 4] = 2u; rec[0x70 / 4] = 5u;
    rec[0x10 / 4] = 1u; expect(PORT_POWER_BATTERY, 90u); CHECK(!(info.flags & PORT_POWER_EXHAUSTED));
    rec[0x10 / 4] = 2u; expect(PORT_POWER_BATTERY, 90u); CHECK(info.flags & PORT_POWER_EXHAUSTED);

    /* off again, and more modules than places */
    body(5u, 5u);
    CHECK(set_floor(1u, 0u) == FX_OK && !info.floor && !fx_z63_power_refuses_settings());
    CHECK(resource(FX_RESOURCE_DETACH, 1u, 0) == FX_OK);
    for (uint64_t t = 10u; t < 18u; ++t) CHECK(resource(FX_RESOURCE_ATTACH, t, 1) == FX_OK);
    CHECK(resource(FX_RESOURCE_ATTACH, 18u, 1) == FX_BUDGET);
    CHECK(fx_z63_module_service(FX_Z63_MODULE_SERVICE_FIRST - 1u, FX_RESOURCE_ATTACH, &owner, 1u, 1, 0, 0) == FX_ARGUMENT);
    printf("camera.power.status: %u checks, %u failed\n", checks, failed);
    return failed != 0u;
}
