#ifndef FENESTRA_Z63_OPEN_GATE_H
#define FENESTRA_Z63_OPEN_GATE_H

#include "fenestra_opengate_service.h"
#include "fenestra_platform.h"
#include <stdatomic.h>
#include <stdint.h>

struct FxZ63PortState;

/* Appended at the tail of FxZ63PortState: the single validated Open Gate
 * policy published once by the opengate WLM. One seqlock covers the whole
 * compact policy so a hook reads either a complete policy or fails closed. */
typedef struct {
    _Atomic uint32_t sequence, valid, revision;
    _Atomic uint32_t owner, generation, detached;
    _Atomic uint64_t lease;
    _Atomic uint32_t words[sizeof(FxZ63OpenGatePolicy) / sizeof(uint32_t)];
} FxZ63OpenGateHook;

FxResult fx_z63_opengate_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                  const FxServiceRequest *, FxServiceReply *);
uint32_t fx_z63_opengate_policy_revision(struct FxZ63PortState *);

uint64_t fx_z63_frame_row_state(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_frame_cursor(uint64_t, uint64_t, uint64_t, uint64_t,
                             uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_frame_mark(uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_frame_select(uint64_t, uint64_t, uint64_t, uint64_t,
                             uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_plan(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_nraw_header(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_prores_container(uint64_t, uint64_t, uint64_t, uint64_t,
                                          uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_prores_raw_container(uint64_t, uint64_t, uint64_t, uint64_t,
                                              uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_replan(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_dims(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_sens(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_leaf_eb40(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_leaf_ebc0(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_leaf_ec38(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_leaf_ee00(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_classify(uint64_t, uint64_t, uint64_t, uint64_t,
                                  uint64_t, uint64_t, uint64_t, uint64_t);
void fx_z63_opengate_classify_diag(uint32_t out[5]);

/* Read-only Open Gate trace for DIAG.TXT: the latched plan, the live stock
 * words it was raised against, the ten geometry table words, the sensor and
 * record copies, the classifier inputs/outputs and the adapter hit counts.
 * All fields are sampled atomically or from the fixed stock words; nothing
 * here writes camera state. */
typedef struct {
    uint32_t policy_revision, policy_ready;
    uint32_t latch, latch_file, plan_mode, rate;
    uint32_t file_type, size_slot, rate_slot;
    uint32_t movie_word, pipe_state, pipe_class;
    uint16_t sync[10];
    uint16_t sens_copy1_w, sens_copy1_rows;
    uint16_t sens_copy2_w, sens_copy2_rows, sens_copy2_rows58;
    uint16_t rec6_w, rec6_row0, rec6_row19e, rec6_row1f4;
    uint16_t rec6_blk0, rec6_blk1, rec4_blk0, rec4_blk1;
    uint32_t cls_in0, cls_in4, cls_stock, cls_out, cls_hits;
    uint32_t cls5_in0, cls5_in4, cls5_stock, cls5_out, cls5_hits;
    uint32_t cls_act_in0, cls_act_in4, cls_act_stock, cls_act_out;
    uint32_t cls_calls, cls_type5, cls_active;
    uint32_t fix_plan, fix_header, fix_sens, fix_dims;
    uint32_t prores_rows, prores_samples;
} FxZ63OpenGateDiag;

void fx_z63_opengate_diag(FxZ63OpenGateDiag *out);
uint64_t fx_z63_opengate_diag_sig(void);

int fx_z63_opengate_fix_plan_record(uintptr_t record, uintptr_t stock_block,
                                    uintptr_t open_block, uint32_t kind);
int fx_z63_opengate_fix_nraw_header(uintptr_t buffer, uint32_t kind);
int fx_z63_opengate_sync(uint32_t kind);
uint32_t fx_z63_opengate_plan_kind(void);
int fx_z63_opengate_slots_allow(uint32_t kind);
uint32_t fx_z63_opengate_latched_file_type(void);
int fx_z63_opengate_prores_row(const volatile uint64_t *row, uint64_t *num, uint64_t *den);
int fx_z63_opengate_prores_geometry(uint32_t file_type, uint32_t kind,
                                    uint32_t *stock_width, uint32_t *stock_height,
                                    uint32_t *open_height);
uint64_t fx_z63_opengate_value(uint32_t stock, uint32_t open, uint32_t size);
/* opengate_af.c: AF, zoom, display size and lit points under the latched
 * N-RAW open-gate plan. */
uint64_t fx_z63_af_family(uint64_t, uint64_t, uint64_t, uint64_t,
                          uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_area(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_grid(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_zoom(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_bounds(uint64_t, uint64_t, uint64_t, uint64_t,
                          uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_disp(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_lit(uint64_t, uint64_t, uint64_t, uint64_t,
                       uint64_t, uint64_t, uint64_t, uint64_t);

/* ---- Open Gate read-only runtime dump (diagnostic package only) ---------
 * Fixed binary layout for FENESTRA\OGDUMP.BIN. Nothing here writes camera
 * state: snapshots are memory-only copies taken at low rate from the photo
 * mark and movie plan/classify hooks; the card writer runs from the settings
 * worker after APP_READY and only while the camera is idle after a recording
 * or burst. */
#define FX_Z63_OGDUMP_VERSION 1u
#define FX_Z63_OGDUMP_HEADER_BYTES 0x600u
#define FX_Z63_OGDUMP_SNAPSHOT_BYTES 0x1600u
#define FX_Z63_OGDUMP_SNAPSHOT_COUNT 4u
#define FX_Z63_OGDUMP_RECORD_BYTES 0x135000u

enum {
    FX_Z63_OG_SNAP_IDLE = 0u,
    FX_Z63_OG_SNAP_BURST = 1u,
    FX_Z63_OG_SNAP_OPEN_GATE = 2u,
    FX_Z63_OG_SNAP_NORMAL_16_9 = 3u,
    FX_Z63_OG_SNAP_KINDS = 4u,
};
enum {
    FX_Z63_OG_SAMPLE_IDLE = 0u,
    FX_Z63_OG_SAMPLE_PHOTO_MARK = 1u,
    FX_Z63_OG_SAMPLE_PLAN = 2u,
    FX_Z63_OG_SAMPLE_CLASSIFY = 3u,
};
#define FX_Z63_OG_SNAP_FLAG_RECORD_VALID 1u
#define FX_Z63_OG_SNAP_FLAG_RECORD_WHY_SHIFT 8u

typedef struct {
    uint32_t magic, version, kind, sequence, capture_tick, trigger, sample_count, flags;
    uint32_t policy_revision, policy_ready, latch, latch_file, plan_mode, rate;
    uint32_t file_type, size_slot, rate_slot, movie_word, pipe_state, pipe_class;
    uint32_t movie_work, movie_out, movie_state, plan_kind, h265_active;
    uint32_t record_phase, record_token, record_handle, record_kind;
    uint32_t record_h265_open, record_auto_active;
    uint32_t photo_release_input, photo_release_state, photo_release_tier, photo_running;
    uint32_t pc_used, pc_rejected, pc_admitted, pc_kept, pc_published, pc_refused;
    uint32_t pc_last_refused;
    uint16_t sync[10];
    uint16_t sync_pad;
    uint8_t sens_copy1[0x80];
    uint8_t sens_copy2[0x80];
    uint8_t rec6[0x220];
    uint8_t rec4[0x220];
    uint8_t enc_res[2][0x470];
    uint8_t enc_src[2][0x220];
    uint8_t record_head[0x40];
    uint8_t record_sel[0x40];
    uint8_t record_b00[0x100];
    uint8_t record_600[0x100];
    uint8_t photo_state_raw[0x40];
    uint8_t photo_input_raw[0x20];
} FxZ63OpenGateSnapshot;
_Static_assert(sizeof(FxZ63OpenGateSnapshot) == FX_Z63_OGDUMP_SNAPSHOT_BYTES,
               "OGDUMP snapshot layout");

typedef struct {
    uint8_t magic[8];
    uint32_t version, header_bytes, snapshot_bytes, snapshot_count;
    uint32_t snapshot_offset, record_offset, record_length, record_valid;
    uint32_t record_version;
    int32_t lookup_fallback_index;
    uint32_t lookup_fallback_value;
    uint32_t lookup_scan_key, lookup_scan_index, lookup_scan_value;
    uint32_t descriptor_id, descriptor_offset, descriptor_length;
    uint32_t descriptor_object_index;
    uint32_t object_capacity, object_length, object_word18, object_word20, object_word24;
    uint32_t snapshots_present, sample_total, reserved0;
    uint64_t record_ptr_addr, record_ptr_value, record_base;
    uint64_t descriptor_entry_addr, object_entry_addr;
    uint64_t scan_table_addr, fallback_table_addr, classifier_table_addr;
    uint64_t matrix_table_addr;
    uint8_t descriptor_entry[0x30];
    uint8_t object_entry[0x28];
    uint8_t scan_table[0x368];
    uint8_t fallback_table[0x14];
    uint8_t classifier_table[0x4c];
    uint8_t matrix_table[0xc0];
    uint8_t reserved[0x68];
} FxZ63OgDumpHeader;
_Static_assert(sizeof(FxZ63OgDumpHeader) == FX_Z63_OGDUMP_HEADER_BYTES,
               "OGDUMP header layout");

/* Low-rate memory-only sampling from hot paths. Never performs card or
 * camera-state writes; safe to call from the movie plan/classify and photo
 * mark hooks. */
void fx_z63_opengate_snapshot_sample(uint32_t source);
/* Fail-closed validation of the static record 0x63 descriptor/object entries,
 * the runtime pointer variable and the record version. reason is a bitmask. */
uint32_t fx_z63_opengate_dump_validate(uint32_t *reason);
uint32_t fx_z63_opengate_dump_has_evidence(void);
uint32_t fx_z63_opengate_dump_generation(void);
int fx_z63_opengate_dump_idle(void);
int fx_z63_opengate_dump_begin(void);
void fx_z63_opengate_dump_end(void);
uint32_t fx_z63_opengate_dump_header(uint8_t *out, uint32_t capacity);
uint32_t fx_z63_opengate_dump_snapshot_read(uint32_t kind, uint32_t offset,
                                            uint8_t *out, uint32_t length);
uint32_t fx_z63_opengate_dump_record_read(uint32_t offset, uint8_t *out, uint32_t length);
uint32_t fx_z63_opengate_dump_size(void);
/* Non-zero only in host fixtures: redirects the fixed stock span
 * 0xA02900000..0xA04D00000 into a private buffer at
 * base + (address - 0xA02900000). The 0x47E80000 runtime record is redirected
 * separately through fx_z63_opengate_host_record. */
extern uintptr_t fx_z63_opengate_host_base;
extern uint8_t *fx_z63_opengate_host_record;

#endif
