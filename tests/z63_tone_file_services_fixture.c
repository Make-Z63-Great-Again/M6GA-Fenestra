#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/sdk_services/z63_tone.h"
#include "../src/platform/z63_c201/sdk_services/z63_file.h"
#include "../src/platform/z63_c201/log_interlock.h"
#include "fenestra_z63_sdk.h"
#include "../src/platform/z63_c201/view_assist_runtime.h"

/* ---- native accessor mocks ---- */
static uint32_t mock_get_key, mock_set_key, mock_set_value, mock_get_value;
static int mock_get_calls, mock_set_calls;
static uint32_t mock_get_status = 1u, mock_set_status = 1u;

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    mock_get_calls++;
    mock_get_key = key;
    if (value)
        *value = mock_get_value;
    return mock_get_status;
}

uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    mock_set_calls++;
    mock_set_key = key;
    mock_set_value = value;
    return mock_set_status;
}

/* ---- port state mock ---- */
static FxZ63PortState g_port;
static int g_admits = 1, g_record_busy = 0;

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }
int fx_z63_port_admits_modules(void) { return g_admits; }
int fx_z63_item51_record_busy(void) { return g_record_busy; }

static void tone_request(FxServiceRequest *q, uint32_t op, uint32_t key, uint32_t value)
{
    memset(q, 0, sizeof(*q));
    q->arg[2] = op;
    q->bytes = 8u;
    memcpy(q->data, &key, 4u);
    memcpy(q->data + 4u, &value, 4u);
}

static void test_tone_whitelist(void)
{
    assert(z63_svc_tone_key_allowed(FX_Z63_LOG_FILE_TYPE_KEY));
    assert(z63_svc_tone_key_allowed(FX_Z63_LOG_TONE_KEY_PRORES));
    assert(z63_svc_tone_key_allowed(FX_Z63_LOG_TONE_KEY_H265));
    assert(z63_svc_tone_key_allowed(FX_Z63_VIEW_ASSIST_KEY));
    assert(z63_svc_tone_key_allowed(0x03000f33u));
    assert(z63_svc_tone_key_allowed(0x05000f55u));
    assert(z63_svc_tone_key_allowed(FX_Z63_TONE_KEY_NLOG_NR_LEVEL));
    /* Not in the table: never reaches the native accessor. */
    assert(!z63_svc_tone_key_allowed(0x06000502u));
    assert(!z63_svc_tone_key_allowed(0u));
    assert(!z63_svc_tone_key_allowed(UINT32_MAX));

    /* Recording-busy guard on N-Log NR level key. */
    {
        FxServiceRequest bq;
        FxServiceReply ba;
        memset(&ba, 0, sizeof(ba));
        atomic_store_explicit(&g_port.app_ready, 1u, memory_order_release);
        g_record_busy = 1;
        mock_set_calls = 0;
        tone_request(&bq, FX_Z63_TONE_SET, FX_Z63_TONE_KEY_NLOG_NR_LEVEL, 2u);
        assert(z63_svc_tone_resource(&bq, &ba) == FX_BUSY);
        assert(mock_set_calls == 0);
        g_record_busy = 0;
        atomic_store_explicit(&g_port.app_ready, 0u, memory_order_release);
    }

    FxServiceRequest q;
    FxServiceReply a;
    memset(&a, 0, sizeof(a));
    mock_get_calls = mock_set_calls = 0;
    tone_request(&q, FX_Z63_TONE_GET, 0x06000502u, 0u);
    assert(z63_svc_tone_resource(&q, &a) == FX_CAPABILITY);
    assert(mock_get_calls == 0 && mock_set_calls == 0);
}

static void test_tone_get(void)
{
    FxServiceRequest q;
    FxServiceReply a;
    mock_get_calls = 0;
    mock_get_value = 2u;
    mock_get_status = 1u;
    tone_request(&q, FX_Z63_TONE_GET, FX_Z63_LOG_TONE_KEY_H265, 0u);
    memset(&a, 0, sizeof(a));
    assert(z63_svc_tone_resource(&q, &a) == FX_OK);
    assert(mock_get_calls == 1 && mock_get_key == FX_Z63_LOG_TONE_KEY_H265);
    assert(a.bytes == 4u);
    uint32_t value = 0u;
    memcpy(&value, a.data, sizeof(value));
    assert(value == 2u);

    /* GET must carry no value; a non-zero value is a malformed request. */
    tone_request(&q, FX_Z63_TONE_GET, FX_Z63_LOG_TONE_KEY_H265, 9u);
    assert(z63_svc_tone_resource(&q, &a) == FX_ARGUMENT);
    /* Native failure surfaces as FX_IO. */
    mock_get_status = 0u;
    tone_request(&q, FX_Z63_TONE_GET, FX_Z63_LOG_TONE_KEY_H265, 0u);
    assert(z63_svc_tone_resource(&q, &a) == FX_IO);
    mock_get_status = 1u;
}

static void test_tone_set_app_ready_guard(void)
{
    FxServiceRequest q;
    FxServiceReply a;
    memset(&a, 0, sizeof(a));
    memset(&g_port, 0, sizeof(g_port));
    mock_set_calls = 0;
    tone_request(&q, FX_Z63_TONE_SET, FX_Z63_LOG_FILE_TYPE_KEY, 7u);
    /* Before APP_READY: rejected, native setter never reached. */
    assert(z63_svc_tone_resource(&q, &a) == FX_CAPABILITY);
    assert(mock_set_calls == 0);

    atomic_store_explicit(&g_port.app_ready, 1u, memory_order_release);
    assert(z63_svc_tone_resource(&q, &a) == FX_OK);
    assert(mock_set_calls == 1 && mock_set_key == FX_Z63_LOG_FILE_TYPE_KEY &&
           mock_set_value == 7u);
    atomic_store_explicit(&g_port.app_ready, 0u, memory_order_release);
}

static void test_tone_shape(void)
{
    FxServiceRequest q;
    FxServiceReply a;
    memset(&q, 0, sizeof(q));
    memset(&a, 0, sizeof(a));
    q.arg[2] = FX_Z63_TONE_GET;
    q.bytes = 4u; /* wrong payload size */
    assert(z63_svc_tone_resource(&q, &a) == FX_ARGUMENT);
    tone_request(&q, FX_Z63_TONE_GET + 5u, FX_Z63_LOG_FILE_TYPE_KEY, 0u);
    assert(z63_svc_tone_resource(&q, &a) == FX_ARGUMENT);
    tone_request(&q, FX_Z63_TONE_GET, FX_Z63_LOG_FILE_TYPE_KEY, 0u);
    q.arg[3] = 1u;
    assert(z63_svc_tone_resource(&q, &a) == FX_ARGUMENT);
    assert(z63_svc_tone_resource(0, &a) == FX_ARGUMENT);
    assert(z63_svc_tone_resource(&q, 0) == FX_ARGUMENT);
}

static void test_file_path_rule(void)
{
    assert(z63_svc_file_path_allowed("FN3.CFG", 64u));
    assert(z63_svc_file_path_allowed("PORTS\\X.WLM", 64u));
    assert(z63_svc_file_path_allowed("a/b/c.txt", 64u));
    /* Relative LUT folders are allowed for directory listing. */
    assert(z63_svc_file_path_allowed("LUTS\\NLOG", 64u));
    assert(z63_svc_file_path_allowed("LUTS/SLOG3", 64u));
    /* Drive-qualified or rooted names are refused at the service edge. */
    assert(!z63_svc_file_path_allowed("B:\\FENESTRA\\X", 64u));
    assert(!z63_svc_file_path_allowed("A:\\DCIM\\100NCZ63\\X.NEF", 64u));
    assert(!z63_svc_file_path_allowed("A:\\FENESTRA\\X", 64u));
    assert(!z63_svc_file_path_allowed("\\FENESTRA\\X", 64u));
    assert(!z63_svc_file_path_allowed("/x", 64u));
    /* Traversal and control/wildcard characters are refused. */
    assert(!z63_svc_file_path_allowed("..\\X", 64u));
    assert(!z63_svc_file_path_allowed("a\\..\\b", 64u));
    assert(!z63_svc_file_path_allowed("a\\.\\b", 64u));
    assert(!z63_svc_file_path_allowed("a\\x*", 64u));
    assert(!z63_svc_file_path_allowed("a\x01", 64u));
    assert(!z63_svc_file_path_allowed("", 64u));
    assert(!z63_svc_file_path_allowed("a\\\\b", 64u));
    assert(!z63_svc_file_path_allowed(0, 64u));
}

int main(void)
{
    test_tone_whitelist();
    test_tone_get();
    test_tone_set_app_ready_guard();
    test_tone_shape();
    test_file_path_rule();
    printf("z63 tone/file services: all assertions passed\n");
    return 0;
}
