#include "subject_prefer.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

/* Births are the camera's time and stay far below 2^56, so that a wish is one word: birth << 8 | id + 1. */
enum { ID_BITS = 8 };
static _Atomic uint64_t wish, until;
static _Atomic uint32_t requests, changed, last, last_mode, forget, active;
/* only the autofocus' task: the user chose, and whom */
static uint32_t users_choice, chosen_known;
static int32_t chosen;
static uint64_t chosen_birth;

int fx_prefer_active(void) { return atomic_load_explicit(&active, memory_order_acquire) != 0u; }

/* The camera keeps a subject the user chose by automatic requests; the choice ends with that subject. */
static int users(const FxPreferRequest *r)
{
    if (atomic_exchange_explicit(&forget, 0u, memory_order_acq_rel)) users_choice = 0u;
    if (r->request == FX_PREFER_BY_USER) { users_choice = 1u; chosen_known = 0u; return 1; }
    if (!users_choice || r->request != FX_PREFER_AUTOMATIC) return 0;
    if (r->current < 0) users_choice = 0u;
    else if (!chosen_known) { chosen_known = 1u; chosen = r->current; chosen_birth = r->current_birth; }
    else if (chosen != r->current || chosen_birth != r->current_birth) users_choice = 0u;
    return users_choice != 0u;
}

static uint32_t decide(const FxPreferRequest *r, uint64_t w)
{
    if (r->request != FX_PREFER_AUTOMATIC) return PREFER_OTHER_MODE;
    if (!r->people) return PREFER_NOT_PEOPLE;
    if (fx_prefer_ms() >= atomic_load_explicit(&until, memory_order_acquire)) return PREFER_OLD;
    const int32_t id = (int32_t)(w & ((1u << ID_BITS) - 1u)) - 1;
    const FxPreferSubject s = fx_prefer_subject(id);
    if (!s.there || s.birth != w >> ID_BITS) return PREFER_GONE;
    if (r->current == id) return PREFER_ALREADY;
    if (!s.offered) return PREFER_NOT_OFFERED;
    if (r->focusing && r->current >= 0) return PREFER_FOCUSING;
    /* taken back or changed meanwhile? */
    return atomic_load_explicit(&wish, memory_order_acquire) == w ? PREFER_DONE : PREFER_GONE;
}

int32_t fx_prefer_request(const FxPreferRequest *r)
{
    const uint64_t w = atomic_load_explicit(&wish, memory_order_acquire);
    const int by_user = users(r);                             /* also without a wish: there may be one later */
    atomic_fetch_add_explicit(&requests, 1u, memory_order_relaxed);
    if (!w) return -1;
    const uint32_t what = by_user ? (uint32_t)PREFER_USERS_CHOICE : decide(r, w);
    atomic_store_explicit(&last, what, memory_order_relaxed);
    atomic_store_explicit(&last_mode, r->mode, memory_order_relaxed);
    if (what != PREFER_DONE) return -1;
    atomic_fetch_add_explicit(&changed, 1u, memory_order_relaxed);
    return (int32_t)(w & ((1u << ID_BITS) - 1u)) - 1;
}

FxResult fx_prefer_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    PreferStatus s = {.reason = fx_prefer_place(), .id = -1};
    if (op == PREFER_SET) {
        PreferSubject p;
        if (q->bytes != sizeof(p)) return FX_ARGUMENT;
        memcpy(&p, q->data, sizeof(p));
        if (p.id < 0 || p.id >= fx_prefer_ids || !p.birth || p.birth >> (64 - ID_BITS) || !p.lease_ms || p.lease_ms > PREFER_LEASE_MAX) return FX_ARGUMENT;
        if (s.reason != PREFER_READY) return FX_STATE;
        const uint64_t w = p.birth << ID_BITS | (uint64_t)(p.id + 1);
        /* never the new time with the old subject */
        if (atomic_load_explicit(&wish, memory_order_acquire) != w) atomic_store_explicit(&wish, 0u, memory_order_release);
        atomic_store_explicit(&until, fx_prefer_ms() + p.lease_ms, memory_order_release);
        atomic_store_explicit(&wish, w, memory_order_release);
    } else if (q->bytes) return FX_ARGUMENT;
    else if (op == PREFER_CLEAR) {
        atomic_store_explicit(&wish, 0u, memory_order_release);
        atomic_store_explicit(&forget, 1u, memory_order_release);
    }
    else if (op != PREFER_STATUS) return FX_ARGUMENT;
    atomic_store_explicit(&active, 1u, memory_order_release);
    const uint64_t w = atomic_load_explicit(&wish, memory_order_acquire);
    if (w) { s.birth = w >> ID_BITS; s.id = (int32_t)(w & ((1u << ID_BITS) - 1u)) - 1; }
    s.requests = atomic_load_explicit(&requests, memory_order_relaxed);
    s.changed = atomic_load_explicit(&changed, memory_order_relaxed);
    s.last = atomic_load_explicit(&last, memory_order_relaxed);
    s.mode = atomic_load_explicit(&last_mode, memory_order_relaxed);
    memcpy(a->data, &s, sizeof(s));
    a->bytes = (uint32_t)sizeof(s);
    return FX_OK;
}

void fx_prefer_stop(void)
{
    atomic_store_explicit(&wish, 0u, memory_order_release);
    atomic_store_explicit(&active, 0u, memory_order_release);
    atomic_store_explicit(&forget, 1u, memory_order_release);
}
