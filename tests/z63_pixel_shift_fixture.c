#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/sdk_services/z63_pixel_shift.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *name;
    uint32_t size;
    uint32_t directory;
} FsItem;

typedef struct {
    const char *path;
    const FsItem *items;
    uint32_t count;
} FsDir;

static const FsItem too_deep_items[] = {
    {"DSC_0004.NEF", 400u, 0u},
};
static const FsItem grandchild_items[] = {
    {"DSC_0003.NEF", 300u, 0u},
    {"TOO_DEEP", 0u, 1u},
};
static const FsItem child_items[] = {
    {"DSC_0002.NEF", 200u, 0u},
    {"DSC_0001.NEF", 100u, 0u},
    {"SUB", 0u, 1u},
    {"IGNORE.JPG", 3u, 0u},
};
static const FsItem root_items[] = {
    {"100NIKON", 0u, 1u},
    {"ROOT.NEF", 1234u, 0u},
    {"SKIP.JPG", 1u, 0u},
    {"DSC_0009.NEF", 999u, 0u},
};
static const FsDir dirs[] = {
    {"A:\\DCIM", root_items, 4u},
    {"A:\\DCIM\\100NIKON", child_items, 4u},
    {"A:\\DCIM\\100NIKON\\SUB", grandchild_items, 2u},
    {"A:\\DCIM\\100NIKON\\SUB\\TOO_DEEP", too_deep_items, 1u},
};

typedef struct {
    uint32_t used, dir, position;
} FsFd;

static FsFd fds[8];
static uint32_t opens, closes;

static int path_eq(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

uint32_t fx_z63_test_pixel_shift_preferred(void)
{
    return 3u;
}

uint32_t fx_z63_test_pixel_shift_dir_open(const char *path, int32_t *fd)
{
    uint32_t slot = 0u;
    while (slot < 8u && fds[slot].used)
        ++slot;
    if (slot >= 8u)
        return UINT32_C(0x80000001);
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(dirs) / sizeof(dirs[0])); ++i) {
        if (!path_eq(path, dirs[i].path))
            continue;
        fds[slot] = (FsFd){1u, i, 0u};
        *fd = (int32_t)slot;
        ++opens;
        return 0u;
    }
    return UINT32_C(0x80000010);
}

uint32_t fx_z63_test_pixel_shift_dir_next(int32_t fd, void *entry)
{
    if (fd < 0 || fd >= 8 || !fds[fd].used)
        return UINT32_C(0x80000001);
    FsFd *cursor = &fds[fd];
    const FsDir *dir = &dirs[cursor->dir];
    if (cursor->position >= dir->count)
        return UINT32_C(0x80000030);
    const FsItem *item = &dir->items[cursor->position++];
    uint8_t *raw = (uint8_t *)entry;
    memset(raw, 0, 0x220u);
    uint32_t length = (uint32_t)strlen(item->name);
    if (length < 12u) {
        memcpy(raw, item->name, length + 1u);
    } else {
        for (uint32_t i = 0u; i < length; ++i) {
            raw[14u + 2u * i] = (uint8_t)item->name[i];
            raw[15u + 2u * i] = 0u;
        }
    }
    raw[0x20e] = item->directory ? 0x10u : 0x20u;
    raw[0x218] = (uint8_t)(item->size & 0xffu);
    raw[0x219] = (uint8_t)((item->size >> 8) & 0xffu);
    raw[0x21a] = (uint8_t)((item->size >> 16) & 0xffu);
    raw[0x21b] = (uint8_t)((item->size >> 24) & 0xffu);
    return 0u;
}

uint32_t fx_z63_test_pixel_shift_dir_close(int32_t fd)
{
    if (fd < 0 || fd >= 8 || !fds[fd].used)
        return UINT32_C(0x80000001);
    fds[fd].used = 0u;
    ++closes;
    return 0u;
}

static FxResult call(FxZ63PortState *port, uint32_t operation,
                     const void *data, uint32_t bytes, FxServiceReply *reply)
{
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.arg[2] = operation;
    request.bytes = bytes;
    if (data && bytes)
        memcpy(request.data, data, bytes);
    memset(reply, 0, sizeof(*reply));
    return z63_svc_pixel_shift_call(port, &request, reply);
}

static FxZ63PixelShiftStatus status(FxZ63PortState *port)
{
    FxServiceReply reply;
    assert(call(port, FX_Z63_PIXEL_SHIFT_STATUS, NULL, 0u, &reply) == FX_OK);
    assert(reply.bytes == sizeof(FxZ63PixelShiftStatus));
    FxZ63PixelShiftStatus value;
    memcpy(&value, reply.data, sizeof(value));
    return value;
}

typedef struct {
    uint32_t steps;
} Runner;

static int step_runner(FxZ63PortState *port, void *ctx, uint32_t quantum)
{
    Runner *runner = (Runner *)ctx;
    assert(quantum == FX_Z63_PIXEL_SHIFT_STEP_PIXELS);
    ++runner->steps;
    fx_z63_pixel_shift_progress(port, runner->steps * 200u, 800u);
    return runner->steps < 3u ? FX_BUSY : FX_OK;
}

static void select_four(FxZ63PortState *port)
{
    FxZ63PixelShiftSelection selection;
    memset(&selection, 0, sizeof(selection));
    selection.count = 4u;
    selection.scan_index[0] = 0u;
    selection.scan_index[1] = 1u;
    selection.scan_index[2] = 2u;
    selection.scan_index[3] = 3u;
    FxServiceReply reply;
    assert(call(port, FX_Z63_PIXEL_SHIFT_SELECT, &selection,
                (uint32_t)sizeof(selection), &reply) == FX_OK);
}

static void test_scan_select_and_bounds(void)
{
    FxZ63PortState port;
    memset(&port, 0, sizeof(port));
    fx_z63_pixel_shift_service_init(&port.pixel_shift.service);
    FxServiceReply reply;
    assert(call(&port, FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u, &reply) == FX_OK);
    FxZ63PixelShiftScanBegin begin;
    memcpy(&begin, reply.data, sizeof(begin));
    assert(reply.bytes == sizeof(begin) && begin.preferred_raw == 3u);
    assert(status(&port).scan_active == 1u);

    uint32_t sizes[32];
    uint32_t count = 0u;
    for (uint32_t calls = 0u; calls < 96u; ++calls) {
        FxZ63PixelShiftScanNext next = {1u, 0u};
        assert(call(&port, FX_Z63_PIXEL_SHIFT_SCAN_NEXT, &next,
                    (uint32_t)sizeof(next), &reply) == FX_OK);
        FxZ63PixelShiftScanEntry entry;
        memcpy(&entry, reply.data, sizeof(entry));
        assert(reply.bytes == sizeof(entry));
        if (entry.has_entry) {
            assert(count < 32u && entry.index == count);
            sizes[count] = entry.bytes_low;
            if (entry.index == 0u) {
                assert(strcmp(entry.path, "A:\\DCIM\\100NIKON\\DSC_0002.NEF") == 0);
                assert(entry.bytes_low == 200u);
            }
            ++count;
            assert(entry.count == count);
        }
        if (entry.done)
            break;
    }
    assert(count == 5u && sizes[4] == 999u);
    FxZ63PixelShiftStatus scanned = status(&port);
    assert(scanned.scan_active == 0u && scanned.runner_present == 0u);
    assert(status(&port).busy == 0u);
    assert(opens == closes);

    FxZ63PixelShiftSelection bad;
    memset(&bad, 0, sizeof(bad));
    bad.count = 4u;
    bad.scan_index[0] = 0u;
    bad.scan_index[1] = 0u;
    bad.scan_index[2] = 1u;
    bad.scan_index[3] = 2u;
    assert(call(&port, FX_Z63_PIXEL_SHIFT_SELECT, &bad,
                (uint32_t)sizeof(bad), &reply) == FX_ARGUMENT);
    bad.scan_index[1] = 5u;
    assert(call(&port, FX_Z63_PIXEL_SHIFT_SELECT, &bad,
                (uint32_t)sizeof(bad), &reply) == FX_ARGUMENT);
    select_four(&port);
    assert(call(&port, FX_Z63_PIXEL_SHIFT_RUN, NULL, 0u, &reply) == FX_CAPABILITY);

    Runner runner = {0u};
    fx_z63_pixel_shift_set_runner(&port, step_runner, &runner);
    assert(status(&port).runner_present == 1u);
    assert(call(&port, FX_Z63_PIXEL_SHIFT_RUN, NULL, 0u, &reply) == FX_OK);
    FxZ63PixelShiftStatus running;
    memcpy(&running, reply.data, sizeof(running));
    assert(running.busy == 1u && running.merge_state == FX_Z63_PIXEL_SHIFT_RUNNING);
    assert(call(&port, FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u, &reply) == FX_BUSY);
    for (uint32_t i = 0u; i < 3u; ++i) {
        assert(call(&port, FX_Z63_PIXEL_SHIFT_STEP, NULL, 0u, &reply) == FX_OK);
        FxZ63PixelShiftStatus step;
        memcpy(&step, reply.data, sizeof(step));
        assert(step.progress_staged == (i + 1u) * 200u);
        if (i < 2u)
            assert(step.merge_state == FX_Z63_PIXEL_SHIFT_RUNNING);
        else
            assert(step.merge_state == FX_Z63_PIXEL_SHIFT_DONE &&
                   step.completion_sequence == 1u);
    }
    assert(runner.steps == 3u);
    assert(call(&port, FX_Z63_PIXEL_SHIFT_STEP, NULL, 0u, &reply) == FX_STATE);

    runner.steps = 0u;
    assert(call(&port, FX_Z63_PIXEL_SHIFT_RUN, NULL, 0u, &reply) == FX_OK);
    assert(call(&port, FX_Z63_PIXEL_SHIFT_CANCEL, NULL, 0u, &reply) == FX_OK);
    FxZ63PixelShiftStatus cancelled;
    memcpy(&cancelled, reply.data, sizeof(cancelled));
    assert(cancelled.merge_state == FX_Z63_PIXEL_SHIFT_CANCELLED &&
           cancelled.completion_sequence == 2u);
    assert(call(&port, FX_Z63_PIXEL_SHIFT_STEP, NULL, 0u, &reply) == FX_STATE);

    runner.steps = 0u;
    assert(call(&port, FX_Z63_PIXEL_SHIFT_RUN, NULL, 0u, &reply) == FX_OK);
    fx_z63_pixel_shift_notify_complete(&port, 7u);
    FxZ63PixelShiftStatus failed = status(&port);
    assert(failed.merge_state == FX_Z63_PIXEL_SHIFT_FAILED &&
           failed.last_result == 7u && failed.completion_sequence == 3u);
    fx_z63_pixel_shift_notify_complete(&port, 0u);
    assert(status(&port).merge_state == FX_Z63_PIXEL_SHIFT_DONE &&
           status(&port).completion_sequence == 4u);

    fx_z63_pixel_shift_hook_reset(&port);
    FxZ63PixelShiftStatus reset = status(&port);
    assert(reset.busy == 0u && reset.runner_present == 0u &&
           reset.scan_active == 0u);
    assert(call(&port, FX_Z63_PIXEL_SHIFT_RUN, NULL, 0u, &reply) == FX_STATE);
    puts("z63 pixel shift v2 service fixture: PASS");
}

int main(void)
{
    test_scan_select_and_bounds();
    return 0;
}
