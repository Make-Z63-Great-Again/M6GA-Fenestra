"""Host checks for camera.video.quality v2 and camera.video.prores v1."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
H265 = MS / 'rewrite/h265_quality/src'
PRORES = MS / 'rewrite/prores_grades/src'

HARNESS = r'''
#include <assert.h>
#include <string.h>
#include "services.h"
#include "recording_state.h"
#include "rewrite_port.h"
#include "port_video_rates.h"
#include "port_opengate.h"
#include "h265_quality_port.h"
#include "prores_grades_description.h"
#include "prores_grades_firmware.h"
#include "prores_grades_writer.h"

static int master = 1;
int fx_z63_port_master_on(void) { return master; }

static unsigned calls;
static RwprVideoDescription description;
#ifdef SIMULATED_WRITER
static uint32_t encoder_copy;
#endif
uint64_t fx_z63_opengate_prores_container(uint64_t obj, uint64_t a1, uint64_t a2, uint64_t a3,
                                         uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    assert(obj == 0x6000u && !(a1 | a2 | a3 | a4 | a5 | a6 | a7));
    ++calls;
    description = (RwprVideoDescription){.size = {0,0,0,86}, .data_format = {'a','p','c','h'},
        .height = {14,0}, .compressor_name = "\x13" "Apple ProRes 422 HQ"};
    return 7u;
}

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)at; (void)bytes;
#ifdef SIMULATED_WRITER
    static const uint32_t start = 0x14000400u, describe = 0x94000400u;
    static const uint32_t resume = RWPR_START_RESUME_WORD, entry = RWPR_DESCRIBE_ENTRY_WORD;
    static const uint8_t sample[86];
    static const uint64_t buffer = 0x7000u;
    static uint32_t field;
    if (at == 0x6000u + RWPR_DESCRIBE_BUFFER) return (const uint8_t *)&buffer;
    if (at == buffer && bytes == sizeof description) return (const uint8_t *)&description;
    if (at == RWPR_ENCODER_GRADE_COPY) return (const uint8_t *)&encoder_copy;
    if (at == RWPR_START_SITE) return (const uint8_t *)&start;
    if (at == RWPR_START_RESUME) return (const uint8_t *)&resume;
    if (at == RWPR_DESCRIBE_CALL) return (const uint8_t *)&describe;
    if (at == RWPR_DESCRIBE_FUNCTION) return (const uint8_t *)&entry;
    if (at == RWPR_TEMPLATE && bytes == sizeof sample) return sample;
    if (at == RWPR_ENCODER_GRADE_FIELD) return (const uint8_t *)&field;
#endif
    assert(0 && "unexpected firmware access");
    return 0;
}

static uint32_t start_grade(uint32_t stock) {
    RwRegs regs = {.x[8] = stock, .x[9] = RWPR_ENCODER_GRADE_FIELD};
    rwpr_on_encoder_start(&regs);
    return (uint32_t)regs.x[8];
}

int main(void) {
    assert(rwpr_on_describe(0x6000u) == 7u && calls == 1u);
    assert(rwpr_format_is(description.data_format, RWPR_HQ));
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    ProresGradeStatus grade;
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_STATUS, &q, &a) == FX_OK);
    assert(a.bytes == sizeof grade);
    memcpy(&grade, a.data, sizeof grade);
    assert(!grade.active && grade.grade == RWPR_HQ);
#ifndef SIMULATED_WRITER
    assert(!grade.ready && grade.reason == 3u && grade.reason == FX_CAPABILITY);
#endif
    RwprPolicyRecord p = {.magic = RWPR_POLICY_MAGIC, .version = RWPR_POLICY_VERSION,
        .bytes = sizeof p, .grades = 3u, .row = {
            {0u, {'a','p','c','h'}, 3u, "\x02HQ"}, {1u, {'a','p','c','n'}, 2u, "\x03" "422"}}};
    p.check = rwpr_crc32(&p, offsetof(RwprPolicyRecord, check));
    ProresGradeSet set = {.grade = RWPR_422};
    memcpy(set.policy, &p, sizeof p);
    q.bytes = sizeof set;
    memcpy(q.data, &set, sizeof set);
    FxResult result = fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a);
    assert(a.bytes == sizeof grade);
    memcpy(&grade, a.data, sizeof grade);
#ifdef SIMULATED_WRITER
    assert(result == FX_OK && grade.ready && grade.active && !grade.reason);
    assert(start_grade(0u) == RWPR_HQ);  /* idle */
    fx_z63_recording_begin();
    assert(start_grade(4u) == 4u);       /* ProRes RAW */
    master = 0;
    assert(start_grade(0u) == RWPR_HQ);
    master = 1;
    encoder_copy = start_grade(0u);
    assert(encoder_copy == RWPR_422);
    assert(rwpr_on_describe(0x6000u) == 7u && calls == 2u);
    assert(rwpr_format_is(description.data_format, RWPR_422) && description.height[0] == 14u);
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_BUSY);
    fx_z63_recording_stopping();
    assert(start_grade(0u) == RWPR_HQ);
    fx_z63_prores_grade_service.stop();
    fx_z63_recording_stopped();
    fx_z63_recording_begin();   /* no service tick between recordings */
    assert(start_grade(0u) == RWPR_HQ);
    fx_z63_recording_stopped();
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_422);
    encoder_copy = RWPR_HQ;
    assert(rwpr_on_describe(0x6000u) == 7u && calls == 3u);
    assert(rwpr_format_is(description.data_format, RWPR_HQ) && rwpr_writer_precheck() == FX_STATE);
    fx_z63_recording_stopped();
    fx_z63_prores_grade_service.stop();
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_422);
    fx_z63_rewrite_shutdown();
    fx_z63_recording_stopped();
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_HQ);
#else
    assert(result == FX_CAPABILITY && !grade.ready && !grade.active && grade.grade == RWPR_HQ);
    assert(grade.reason == FX_CAPABILITY);
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    q.bytes = 0u;
    assert(rate->shared(FX_RESOURCE_CALL, 0, 7u, &q, &a) == FX_OK);
    RwhqStatus h;
    assert(a.bytes == sizeof h);
    memcpy(&h, a.data, sizeof h);
    assert(!h.available && !h.writable && h.percent == 100u && h.blocked_by == RWHQ_REASON_UNVERIFIED);
    assert(h.unverified == (RWHQ_UNVERIFIED_SESSION | RWHQ_UNVERIFIED_RATE_USERS |
                            RWHQ_UNVERIFIED_RATE_CLASS | RWHQ_UNVERIFIED_IDLE_ROWS));
    RwhqRequest request = {sizeof request, RWHQ_VERSION, h.revision, 45u, RWHQ_FORMATS_ALL, 0u};
    q.arg[2] = RWHQ_OP_SET;
    q.bytes = sizeof request;
    memcpy(q.data, &request, sizeof request);
    assert(rate->shared(FX_RESOURCE_CALL, 0, 7u, &q, &a) == FX_CAPABILITY);
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_HQ);
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
#endif
    return 0;
}
'''


class VideoRatesTest(unittest.TestCase):
    def run_host(self, *flags):
        clang = shutil.which('clang')
        if not clang:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'rates.exe'
            subprocess.run([
                clang, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', *flags,
                *(f'-I{p}' for p in (ROOT / 'include', MS, MS / 'port_abi', H265, PRORES)),
                ROOT / 'src/memory.c', MS / 'recording_state.c', MS / 'rewrite_port.c', MS / 'video_rates.c',
                *H265.glob('*.c'), *PRORES.glob('*.c'), '-x', 'c', '-', '-o', exe,
            ], input=HARNESS, text=True, check=True, timeout=60)
            subprocess.run([exe], check=True, timeout=15)

    def test_default_locks(self):
        self.run_host()

    def test_prores_recording_window(self):
        self.run_host('-DSIMULATED_WRITER', '-DRWPR_FACT_PHASE_VERIFIED=1',
                      f'-DRWPR_TEMPLATE_CRC32={zlib.crc32(bytes(86))}u')


if __name__ == '__main__':
    unittest.main()
