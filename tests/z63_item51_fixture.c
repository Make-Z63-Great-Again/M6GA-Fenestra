#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/fenestra_gate.h"
#include "../src/platform/z63_c201/menu_layout.h"
#include "../src/platform/z63_c201/sdk_services/z63_menu.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint64_t address;
    uint32_t bytes, flags;
    uint8_t digest[32];
} TestPreimage;

static uint8_t preimage_sample[4] = {1u, 2u, 3u, 4u};
static uint8_t raw_preimage_sample[4] = {5u, 6u, 7u, 8u};
static uint8_t wav_preimage_sample[4] = {9u, 10u, 11u, 12u};
TestPreimage fx_z63_item51_preimages[3] = {
    {(uint64_t)(uintptr_t)preimage_sample, 4u, 0u,
     {159u, 100u, 167u, 71u, 225u, 185u, 127u, 19u, 31u, 171u, 182u, 180u, 71u, 41u, 108u, 155u,
      111u, 2u, 1u, 231u, 159u, 179u, 197u, 53u, 110u, 108u, 119u, 232u, 155u, 106u, 128u, 106u}},
    {UINT64_C(0x45501514), 0x24u, 3u, {0}},
    {0u, 0u, 0u, {0}},
};
TestPreimage fx_z63_raw_precapture_preimages[2] = {
    {(uint64_t)(uintptr_t)raw_preimage_sample, 4u, 0u,
     {85u, 229u, 80u, 159u, 128u, 82u, 153u, 130u, 148u, 38u, 110u, 229u, 181u, 12u, 181u, 146u,
      147u, 129u, 145u, 251u, 93u, 103u, 247u, 60u, 172u, 46u, 96u, 176u, 39u, 107u, 27u, 221u}},
    {0u, 0u, 0u, {0}},
};
TestPreimage fx_z63_wav_shutter_preimages[2] = {
    {(uint64_t)(uintptr_t)wav_preimage_sample, 4u, 0u,
     {225u, 232u, 83u, 104u, 74u, 32u, 111u, 22u, 46u, 232u, 0u, 165u, 75u, 105u, 92u, 156u,
      193u, 168u, 209u, 213u, 84u, 164u, 127u, 203u, 19u, 254u, 81u, 34u, 156u, 23u, 119u, 63u}},
    {0u, 0u, 0u, {0}},
};
TestPreimage fx_z63_c6_preimages[2] = {
    {UINT64_C(0x4061dc30), 0x70u, 3u, {0}},
    {0u, 0u, 0u, {0}},
};
TestPreimage fx_z63_c24_preimages[2] = {
    {UINT64_C(0x45303170), 0x58u, 3u, {0}},
    {0u, 0u, 0u, {0}},
};

int fx_z63_test_preimage_mapped(uint64_t address, uint32_t bytes) {
    return bytes == 4u &&
        (address == (uint64_t)(uintptr_t)preimage_sample ||
         address == (uint64_t)(uintptr_t)raw_preimage_sample ||
         address == (uint64_t)(uintptr_t)wav_preimage_sample);
}

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }
FxResult fx_card_port_preimage_check(void);
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memmove(void *dst, const void *src, size_t bytes) { return memmove(dst, src, bytes); }
int fx_memcmp(const void *left, const void *right, size_t bytes) {
    return memcmp(left, right, bytes);
}
static int feature_denied;
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    (void)port; (void)id;
    return !feature_denied;
}
void fx_z63_menu_sync_setup(FxZ63PortState *port) { (void)port; }

static uint32_t dummy_action(void *context) {
    (void)context;
    return 1u;
}

static void test_feature_state(void) {
    FxZ63PortState *p = &host_port;
    memset(p, 0, sizeof(*p));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&p->item51);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);
    uint32_t value = 0u;
    assert(fx_z63_item51_select_nlog_nr(p, FX_Z63_NLOG_NR_NORMAL) == 0);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_SLOG3) == 0);
    assert(fx_z63_item51_select_view_assist(p, FX_Z63_VIEW_ASSIST_ON) == 0);
    atomic_store_explicit(&p->item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    assert(fx_z63_item51_select_nlog_nr(p, FX_Z63_NLOG_NR_NORMAL) == 1);
    assert(fx_z63_item51_nlog_nr(p, &value) == 1 && value == FX_Z63_NLOG_NR_NORMAL);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_LOG3G10) == 1);
    assert(fx_z63_item51_log_type(p, &value) == 1 && value == FX_Z63_LOG_LOG3G10);
    assert(fx_z63_item51_select_view_assist(p, FX_Z63_VIEW_ASSIST_ON) == 1);
    assert(fx_z63_item51_view_assist(p, &value) == 1 && value == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_z63_item51_select_nlog_nr(p, FX_Z63_NLOG_NR_COUNT) == 0);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_COUNT) == 0);
    assert(fx_z63_item51_select_view_assist(p, FX_Z63_VIEW_ASSIST_COUNT) == 0);
    atomic_store_explicit(&p->item51.allowed,
                          FX_Z63_ITEM51_ALLOW_LOG_ALL & ~FX_Z63_ITEM51_ALLOW_LOG_TYPE,
                          memory_order_release);
    assert(fx_z63_item51_log_type(p, &value) == 0);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_SLOG3) == 0);
    atomic_store_explicit(&p->item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(fx_z63_item51_select_nlog_nr(p, FX_Z63_NLOG_NR_HIGH) == 0);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_SLOG3) == 0);
    assert(fx_z63_item51_select_view_assist(p, FX_Z63_VIEW_ASSIST_OFF) == 0);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_item51_nlog_nr(p, &value) == 0);
    assert(fx_z63_item51_log_type(p, &value) == 0);
    assert(fx_z63_item51_view_assist(p, &value) == 0);
}

static void test_layout(void) {
    FxNativeRow stock_rows[FX_Z63_VIDEO_STOCK_ROWS];
    uintptr_t stock_events[FX_Z63_VIDEO_STOCK_ROWS];
    FxNativeRow rows[FX_Z63_VIDEO_ROWS];
    uintptr_t events[FX_Z63_VIDEO_ROWS];
    FxNativeEvent handlers[FX_Z63_MENU_HANDLERS][FX_Z63_MENU_HANDLER_EVENTS];
    FxNativeEvent source[FX_Z63_MENU_HANDLER_EVENTS];
    FxNativeEvent iso_source[FX_Z63_MENU_HANDLER_EVENTS];
    memset(stock_rows, 0, sizeof(stock_rows));
    memset(stock_events, 0, sizeof(stock_events));
    memset(source, 0, sizeof(source));
    memset(iso_source, 0, sizeof(iso_source));
    stock_rows[9].word[4] = 0x10104du;
    stock_rows[9].word[6] = FX_Z63_VIDEO_NRAW_STOCK_ROW_ID;
    stock_rows[10].word[0] = 0x123u;
    stock_rows[19].word[6] = FX_Z63_VIDEO_ISO_STOCK_ROW_ID;
    source[0].event = 0x2b3u;
    source[FX_Z63_MENU_HANDLER_EVENTS - 2u].event = 0x3f2u;
    iso_source[0].event = 0x2b3u;
    iso_source[1].event = 0x2b8u;
    iso_source[2].event = 0x2ccu;
    iso_source[3].event = 0x2dbu;
    iso_source[FX_Z63_MENU_HANDLER_EVENTS - 1u].event = 0x3f2u;
    stock_events[9] = (uintptr_t)source;
    stock_events[19] = (uintptr_t)iso_source;
    stock_events[10] = 0xabcdu;
    const FxZ63PageRowOp ops[] = {
        {.index = 9u, .replace = 1u, .donor_index = 9u, .row_id = 0x7f40u, .text_id = 1000u, .next_page = 0x7005u, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f41u, .text_id = 1001u, .next_page = 0x7004u, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f42u, .text_id = 1002u, .next_page = 0x7006u, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f43u, .text_id = 1004u, .next_page = 0x7007u, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f44u, .text_id = 1003u, .next_page = 0x700au, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f45u, .text_id = 1005u, .next_page = 0x7019u, .action = (uintptr_t)dummy_action},
        {.index = 19u, .replace = 1u, .donor_index = 19u, .row_id = FX_Z63_VIDEO_ISO_STOCK_ROW_ID, .text_id = 1006u, .next_page = 0x7009u, .action = (uintptr_t)dummy_action},
    };
    uint32_t count = 0u;
    assert(fx_z63_native_page_apply(rows, events, FX_Z63_VIDEO_ROWS,
                                    handlers, FX_Z63_MENU_HANDLERS,
                                    stock_rows, stock_events,
                                    FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                    ops, 7u, &count) == FX_OK);
    assert(count == FX_Z63_VIDEO_ROWS);
    assert(rows[9].word[0] == 1000u && rows[9].word[6] == 0x7f40u);
    assert(rows[10].word[0] == 1001u && rows[11].word[0] == 1002u &&
           rows[12].word[0] == 1004u && rows[12].word[6] == 0x7f43u &&
           rows[13].word[0] == 1003u && rows[13].word[6] == 0x7f44u &&
           rows[14].word[0] == 1005u && rows[14].word[6] == 0x7f45u);
    for (uint32_t r = 9u; r <= 14u; ++r) {
        assert((rows[r].word[4] & UINT32_C(0x221d)) == 0u);
        assert((rows[r].word[4] & UINT32_C(0x40)) == UINT32_C(0x40));
        assert(rows[r].word[4] == UINT32_C(0x00101040));
        assert(rows[r].word[5] == 0xffffu);
    }
    assert(rows[15].word[0] == stock_rows[10].word[0]);
    assert(events[9] == (uintptr_t)handlers[0]);
    assert(events[10] == (uintptr_t)handlers[1]);
    assert(events[11] == (uintptr_t)handlers[2]);
    assert(events[12] == (uintptr_t)handlers[3]);
    assert(events[13] == (uintptr_t)handlers[4]);
    assert(events[14] == (uintptr_t)handlers[5]);
    assert(events[15] == stock_events[10]);
    assert(events[24] == (uintptr_t)handlers[6]);
    assert(handlers[0][0].callback == (uintptr_t)dummy_action);
    assert(handlers[0][0].next == 0x7005u);
    assert(handlers[1][0].next == 0x7004u);
    assert(handlers[2][0].next == 0x7006u);
    assert(handlers[3][0].next == 0x7007u);
    assert(handlers[4][0].next == 0x700au);
    assert(handlers[5][0].next == 0x7019u);
    assert(handlers[6][3].next == 0x7009u);
    {
        uint32_t fcount = 0u;
        assert(fx_z63_native_page_apply(rows, events, FX_Z63_VIDEO_ROWS,
                                        handlers, FX_Z63_MENU_HANDLERS,
                                        stock_rows, stock_events,
                                        FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                        NULL, 0u, &fcount) == FX_OK);
        assert(fcount == FX_Z63_VIDEO_STOCK_ROWS);
        assert(rows[9].word[6] == FX_Z63_VIDEO_NRAW_STOCK_ROW_ID);
        assert(events[9] == stock_events[9]);
        assert(fx_z63_native_page_apply(rows, events, FX_Z63_VIDEO_ROWS,
                                        handlers, FX_Z63_MENU_HANDLERS,
                                        stock_rows, stock_events,
                                        FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                        &ops[1], 1u, &fcount) == FX_OK);
        assert(fcount == FX_Z63_VIDEO_STOCK_ROWS + 1u);
        assert(rows[9].word[6] == FX_Z63_VIDEO_NRAW_STOCK_ROW_ID);
        assert(rows[10].word[0] == 1001u && rows[10].word[6] == 0x7f41u);
        assert(rows[11].word[0] == stock_rows[10].word[0]);
    }
    iso_source[FX_Z63_MENU_HANDLER_EVENTS - 1u].event = 0u;
    assert(fx_z63_native_page_apply(rows, events, FX_Z63_VIDEO_ROWS,
                                    handlers, FX_Z63_MENU_HANDLERS,
                                    stock_rows, stock_events,
                                    FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                    ops, 7u, &count) == FX_INTEGRITY);
    assert(fx_z63_native_page_apply(rows, events, 40u,
                                    handlers, FX_Z63_MENU_HANDLERS,
                                    stock_rows, stock_events,
                                    FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                    ops, 0u, &count) == FX_ARGUMENT);

    uintptr_t monitor_stock[FX_Z63_MONITOR_STOCK_ROWS];
    uintptr_t monitor_events[FX_Z63_MONITOR_STOCK_ROWS];
    FxNativeEvent monitor_source[FX_Z63_MENU_HANDLER_EVENTS];
    FxNativeEvent monitor_handler[FX_Z63_MENU_HANDLER_EVENTS];
    memset(monitor_stock, 0, sizeof(monitor_stock));
    memset(monitor_source, 0, sizeof(monitor_source));
    monitor_source[0].event = 0x2ccu;
    monitor_source[21].event = 0x3f2u;
    monitor_stock[88] = (uintptr_t)monitor_source;
    monitor_stock[1] = 0x1234u;
    FxZ63MonitorLayout monitor_layout = {
        .row = FX_Z63_MONITOR_VIEW_ASSIST_ROW,
        .terminal = 0x3f2u, .page = 0x7009u,
        .action = (uintptr_t)dummy_action, .enabled = 1,
    };
    assert(fx_z63_monitor_layout(monitor_events, monitor_handler, monitor_stock,
                                 &monitor_layout) == FX_OK);
    assert(monitor_events[88] == (uintptr_t)monitor_handler);
    assert(monitor_events[1] == 0x1234u);
    assert(monitor_handler[0].callback == (uintptr_t)dummy_action);
    assert(monitor_handler[0].condition == 0u);
    assert(monitor_handler[0].next == 0x7009u);
    monitor_layout.enabled = 0;
    assert(fx_z63_monitor_layout(monitor_events, monitor_handler, monitor_stock,
                                 &monitor_layout) == FX_OK);
    assert(monitor_events[88] == (uintptr_t)monitor_source);
}

static void test_preimage(void) {
    preimage_sample[0] = 1u;
    fx_z63_item51_preimages[1].flags = 3u;
    assert(fx_card_port_preimage_check() == FX_OK);
    /* Deferred without host-verified bit must fail closed without dereferencing. */
    fx_z63_item51_preimages[1].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    /* Unmarked out-of-stage6 / unmapped address must fail closed without faulting. */
    fx_z63_item51_preimages[1].flags = 0u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_item51_preimages[1].flags = 3u;
    preimage_sample[0] = 0u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    preimage_sample[0] = 1u;
    assert(fx_card_port_preimage_check() == FX_OK);
    raw_preimage_sample[0] = 0u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    raw_preimage_sample[0] = 5u;
    fx_z63_raw_precapture_preimages[0].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_raw_precapture_preimages[0].flags = 0u;
    assert(fx_card_port_preimage_check() == FX_OK);
    wav_preimage_sample[0] = 0u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    wav_preimage_sample[0] = 9u;
    fx_z63_wav_shutter_preimages[0].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_wav_shutter_preimages[0].flags = 0u;
    assert(fx_card_port_preimage_check() == FX_OK);
    fx_z63_c6_preimages[0].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_c6_preimages[0].flags = 3u;
    assert(fx_card_port_preimage_check() == FX_OK);
    fx_z63_c24_preimages[0].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_c24_preimages[0].flags = 3u;
    assert(fx_card_port_preimage_check() == FX_OK);
}

int main(void) {
    test_feature_state();
    test_layout();
    test_preimage();
    return 0;
}
