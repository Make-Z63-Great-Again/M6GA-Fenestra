/* Independent per-recording totals. Retain completed takes for slow worker polls. No waiting or file IO. */
#define NF_FLAG 4096u
#define NF_MASK 8191u
typedef struct {
    _Atomic uint64_t input_peak, raw_peak, output_peak;
    _Atomic uint64_t input_rail, output_rail, new_rail, overflow;
} NfMeter;
typedef struct {
    NfMeter meter[2];
    _Atomic uint64_t frames, protected_frames;
    _Atomic uint32_t protected_blocks, max_reduction_q31, completed_ms;
    _Atomic uint32_t writers, serial, blocks, filtered, refused, first, last, min, max;
    _Atomic uint32_t bad_bytes, bad_mask, rejects[NF_REASONS], sizes[NF_BINS];
    _Atomic uint32_t last_us, max_us, over, pcm, aac, primary, secondary, low24, bare, aligned, bits16;
    _Atomic uint32_t recorder, bits, low, unsigned_top;
    _Atomic uint64_t sum_us;
    _Atomic uint32_t sequence, session, starts, first_ms;
    _Atomic uint64_t peak_above;
    struct {
        _Atomic uint32_t blocks, max_us, over;
        _Atomic uint64_t sum, frames;
    } cost[2];
} NfStats;
static NfStats history[NF_HISTORY];
static _Atomic uint32_t nf_current;
static NfStats *nf_bank(uint32_t serial) { return &history[serial % NF_HISTORY]; }

void fx_nf_session_begin(uint32_t session)
{
    /* Session gates are serialized. The worker may still be reading a retired
       slot, so reset individual atomics inside the snapshot write protocol. */
    const uint32_t seq = nf_current + 1u;
    NfStats *b = nf_bank(seq);
    ++b->writers;
    if (seq >= NF_HISTORY) {
        b->frames = 0;
        b->protected_frames = 0;
        b->protected_blocks = 0;
        b->max_reduction_q31 = 0;
        b->completed_ms = 0;
        b->blocks = 0;
        b->filtered = 0;
        b->refused = 0;
        b->first = 0;
        b->last = 0;
        b->min = 0;
        b->max = 0;
        b->bad_bytes = 0;
        b->bad_mask = 0;
        b->last_us = 0;
        b->max_us = 0;
        b->over = 0;
        b->pcm = 0;
        b->aac = 0;
        b->primary = 0;
        b->secondary = 0;
        b->low24 = 0;
        b->bare = 0;
        b->aligned = 0;
        b->bits16 = 0;
        b->recorder = 0;
        b->bits = 0;
        b->low = 0;
        b->unsigned_top = 0;
        b->sum_us = 0;
        b->starts = 0;
        b->first_ms = 0;
        b->peak_above = 0;
        for (unsigned i = 0; i < NF_BINS; ++i) b->sizes[i] = 0;
        for (unsigned i = 0; i < NF_REASONS; ++i) b->rejects[i] = 0;
        for (unsigned i = 0; i < 2; ++i) {
            NfMeter *m = &b->meter[i];
            m->input_peak = m->raw_peak = m->output_peak = 0;
            m->input_rail = m->output_rail = m->new_rail = m->overflow = 0;
            b->cost[i].blocks = b->cost[i].max_us = b->cost[i].over = 0;
            b->cost[i].sum = b->cost[i].frames = 0;
        }
    }
    b->sequence = seq;
    b->session = session;
    ++b->serial;
    --b->writers;
    atomic_store_explicit(&nf_current, seq, memory_order_release);
}

static void nf_max(_Atomic uint32_t *field, uint32_t val)
{
    uint32_t old = atomic_load(field);
    while (old < val && !atomic_compare_exchange_weak(field, &old, val)) {}
}

static void nf_count(NfStats *bank, uint32_t bytes, uint32_t end_ms)
{
    static const uint32_t lengths[] = {1920, 92160, 96096, 184320, 192192, 21504, 162528, 4096, 8192, 196608};
    atomic_fetch_add(&bank->writers, 1u);
    if (!atomic_fetch_add(&bank->blocks, 1u)) { bank->first = bytes; bank->first_ms = end_ms; }
    bank->last = bytes;
    nf_max(&bank->max, bytes);
    nf_max(&bank->min, ~bytes);
    uint32_t i = 0;
    while (i < NF_BINS - 1u && lengths[i] != bytes) ++i;
    atomic_fetch_add(&bank->sizes[i], 1u);
}

static void nf_end(NfStats *bank)
{
    atomic_fetch_add(&bank->serial, 1u);
    atomic_fetch_sub(&bank->writers, 1u);
}

void fx_nf_reject(uint32_t bytes, uint32_t mask)
{
    fx_record_sound_refuse();
    if (!(atomic_load(&live) & NF_FLAG) || !mask) return;
    NfStats *bank = nf_bank(nf_current);
    const uint32_t end = to_ms(fx_record_sound_ticks());
    nf_count(bank, bytes, end);
    bank->completed_ms = end;
    ++bank->refused;
    bank->bad_bytes = bytes;
    bank->bad_mask = mask;
    for (unsigned i = 0; i < NF_REASONS; ++i)
        if (mask & (1u << i)) { ++bank->rejects[i]; break; }
    nf_end(bank);
}

static void nf_peak(_Atomic uint64_t *value, uint64_t peak)
{
    uint64_t prev = atomic_load_explicit(value, memory_order_relaxed);
    while (prev < peak && !atomic_compare_exchange_weak_explicit(value, &prev, peak,
            memory_order_relaxed, memory_order_relaxed)) {}
}

static NfWide split_total(uint64_t x) { return (NfWide){(uint32_t)x, (uint32_t)(x >> 32)}; }

static void nf_done(NfStats *bank, uint32_t started, const FxSoundPortion *p, const RfxState *s, uint32_t us, uint32_t completed_ms)
{
    nf_count(bank, p->bytes, completed_ms);
    if (started) ++bank->starts;
    nf_peak(&bank->peak_above, s->peak_above_q32);
    bank->completed_ms = completed_ms;
    if (s->protected_frames) {
        atomic_fetch_add_explicit(&bank->protected_frames, s->protected_frames, memory_order_relaxed);
        ++bank->protected_blocks;
        nf_max(&bank->max_reduction_q31, s->max_reduction_q31);
    }
    ++bank->filtered;
    bank->last_us = us;
    nf_max(&bank->max_us, us);
    atomic_fetch_add(&bank->sum_us, us);
    uint32_t frames = p->bytes / (p->sample_bits == 16u ? 4u : 8u);
    /* Once per portion, inside the same writer/serial snapshot as the block counters. */
    atomic_fetch_add_explicit(&bank->frames, frames, memory_order_relaxed);
    for (unsigned i = 0; i < 2; ++i) {
        NfMeter *dst = &bank->meter[i];
        const RfxLevel *src = &s->levels[i];
        nf_peak(&dst->input_peak, src->input_peak);
        nf_peak(&dst->raw_peak, src->raw_peak);
        nf_peak(&dst->output_peak, src->output_peak);
        atomic_fetch_add_explicit(&dst->input_rail, src->input_rail, memory_order_relaxed);
        atomic_fetch_add_explicit(&dst->output_rail, src->output_rail, memory_order_relaxed);
        atomic_fetch_add_explicit(&dst->new_rail, src->new_rail, memory_order_relaxed);
        atomic_fetch_add_explicit(&dst->overflow, src->overflow, memory_order_relaxed);
    }
    const unsigned group = s->protected_frames ? 1u : 0u;
    ++bank->cost[group].blocks;
    nf_max(&bank->cost[group].max_us, us);
    atomic_fetch_add(&bank->cost[group].sum, us);
    atomic_fetch_add(&bank->cost[group].frames, frames);
    if ((uint64_t)us * 48000u > (uint64_t)frames * 1000000u) {
        ++bank->over;
        ++bank->cost[group].over;
    }
    if (p->encoder == FX_SOUND_PCM) ++bank->pcm; else ++bank->aac;
    if (p->recorder == 1u) ++bank->primary; else ++bank->secondary;
    if (p->sample_bits == 16u) ++bank->bits16;
    else if (s->low24) { ++bank->low24; if (s->bare) ++bank->bare; }
    else if (s->known) ++bank->aligned;
    bank->recorder = p->recorder; bank->bits = p->sample_bits;
    bank->low = s->low24; bank->unsigned_top = s->bare && s->low24;
    nf_end(bank);
}

static FxResult nf_call(uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    const uint32_t why = fx_record_sound_place();
    if (op == NF_SWITCH) {
        NfRequest req;
        if (q->bytes != sizeof(req)) return FX_ARGUMENT;
        memcpy(&req, q->data, sizeof(req));
        if (req.magic != NF_MAGIC || req.enable > 1u) return FX_ARGUMENT;
        if (req.enable && why != RECORD_READY) return FX_STATE;
        uint32_t prev = atomic_load(&live);
        if (prev & (NF_FLAG-1u)) return FX_BUSY;
        if (!!(prev & NF_FLAG) != req.enable) {
            /* New epoch clears IIR history even across off/on without a portion. */
            uint32_t next = ((prev & ~NF_MASK) + NF_MASK + 1u) | (req.enable ? NF_FLAG : 0u);
            if (!atomic_compare_exchange_strong(&live, &prev, next)) return FX_BUSY;
        }
        a->bytes = 0;
        return FX_OK;
    }
    uint32_t id = nf_current;
    if (q->bytes == sizeof(id)) memcpy(&id, q->data, sizeof(id));
    else if (q->bytes) return FX_ARGUMENT;
    NfStats *bank = nf_bank(id);
    const uint32_t seq = bank->serial;
    if (bank->writers) return FX_BUSY;
    if (bank->sequence != id) return FX_EMPTY;
    const uint64_t sum = bank->sum_us;
    NfStatus d = {
        .magic=NF_MAGIC, .active=!!(atomic_load(&live)&NF_FLAG), .reason=why, .takes=bank->starts,
        .blocks=bank->blocks, .filtered=bank->filtered, .refused=bank->refused,
        .first_bytes=bank->first, .last_bytes=bank->last, .min_bytes=bank->blocks ? ~bank->min : 0u,
        .max_bytes=bank->max, .bad_bytes=bank->bad_bytes, .bad_mask=bank->bad_mask,
        .timed=bank->filtered, .last_us=bank->last_us, .max_us=bank->max_us,
        .sum_lo=(uint32_t)sum, .sum_hi=(uint32_t)(sum >> 32), .over_budget=bank->over,
        .pcm=bank->pcm, .aac=bank->aac, .primary=bank->primary, .secondary=bank->secondary,
        .low24=bank->low24, .bare=bank->bare, .aligned=bank->aligned, .bits16=bank->bits16,
        .last_recorder=bank->recorder, .last_bits=bank->bits, .last_low24=bank->low, .last_bare=bank->unsigned_top
    };
    for (unsigned i = 0; i < NF_REASONS; ++i) d.rejects[i] = bank->rejects[i];
    for (unsigned i = 0; i < NF_BINS; ++i) d.sizes[i] = bank->sizes[i];
    d.frames = split_total(bank->frames);
    d.protected_frames = split_total(bank->protected_frames);
    d.protected_blocks = bank->protected_blocks;
    d.max_reduction_q31 = bank->max_reduction_q31;
    d.sequence = id;
    d.take_session = bank->session;
    d.first_ms = bank->first_ms;
    d.last_ms = bank->completed_ms;
    d.peak_above_q32 = split_total(bank->peak_above);
    for (unsigned g = 0; g < 2; ++g) {
        d.cost[g].blocks = bank->cost[g].blocks;
        d.cost[g].max_us = bank->cost[g].max_us;
        d.cost[g].over_budget = bank->cost[g].over;
        d.cost[g].sum_us = split_total(bank->cost[g].sum);
        d.cost[g].frames = split_total(bank->cost[g].frames);
    }
    d.session = fx_z63_recording_session();
    const uint32_t end_ms = bank->completed_ms;
    d.idle_ms = d.blocks ? to_ms(fx_record_sound_ticks()) - end_ms : 0u;
    for (unsigned i = 0; i < 2; ++i) {
        const NfMeter *src = &bank->meter[i];
        d.channel[i] = (NfChannel){
            .input_peak = split_total(src->input_peak), .raw_peak = split_total(src->raw_peak),
            .output_peak = split_total(src->output_peak), .input_rail = split_total(src->input_rail),
            .output_rail = split_total(src->output_rail), .new_rail = split_total(src->new_rail),
            .overflow = split_total(src->overflow)
        };
    }
    if (bank->writers || seq != bank->serial) return FX_BUSY;
    _Static_assert(sizeof(d) <= sizeof(a->data), "reply fits");
    memcpy(a->data, &d, sizeof(d));
    a->bytes = sizeof(d);
    return FX_OK;
}
