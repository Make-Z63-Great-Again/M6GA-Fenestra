/* C2.01 still-photo colour only. Addresses from an old slot are compared,
 * never followed. Each dereference is rooted in this stock call's arguments.
 * The owner must revoke tokens permanently before recycling an ISP job. */
#if defined(__aarch64__) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC target ("no-outline-atomics")
#endif
#include <stdint.h>
#include <stddef.h>
#include "photo_sdr_codec_addrs.h"

#include "photo_sdr_frame.h"

typedef uintptr_t U;
typedef uint64_t T;
typedef struct {
    _Atomic T token, poison;
    _Atomic U job, file, args, out, status, pay, nef_large, nef_small;
    U work, ctx, stage;
    unsigned char busy;
    uint32_t seq, size[5], desc[10];
    uint8_t paired, sync, pending, issued, marked, waited, copied, done;
    uint8_t bad, boxed;
    U src;
    _Atomic U quality_args;
} Shot;
enum { N = 16 };
/* Published selectors are atomic. Only the matching slot can be poisoned.
 * Never wait indefinitely, call stock or follow saved pointers under a guard. */
static Shot slots[N];
static _Atomic T prepare_epoch;
static void leave(Shot *s) { __atomic_clear(&s->busy, __ATOMIC_RELEASE); }
static int enter(Shot *s,T t) {
    if (!t) return 0;
    for (unsigned k=0;k<16;k++) {
        if (__atomic_test_and_set(&s->busy,__ATOMIC_ACQUIRE)) continue;
        if (s->token==t) return 1;
        leave(s);
        return 0;
    }
    s->poison=t;
    return 0;
}
static U ptr(U p) { return *(const volatile U *)p; }
static uint32_t word(U p) { return *(const volatile uint32_t *)p; }
static uint8_t byte(U p) { return *(const volatile uint8_t *)p; }
static int valid(Shot *s) {
    T t=s->token;
    if (!t || s->poison==t || !pt_sdr_token_valid(t) || s->token!=t) s->bad=1;
    return !s->bad;
}
static Shot *by_job(U j) {
    for (unsigned i=0;i<N;i++) if (slots[i].token && slots[i].job==j) return slots+i;
    return NULL;
}
static Shot *reserve(T t,U j,U w,U ctx,U file,int sync) {
    Shot *s=by_job(j);
    if (s) { if (s->token==t) s->poison=t; return NULL; }
    for (unsigned i=0;i<N;i++) {
        if (slots[i].token || __atomic_test_and_set(&slots[i].busy,__ATOMIC_ACQUIRE)) continue;
        if (!slots[i].token) { s=slots+i; break; }
        leave(slots+i);
    }
    if (!s) return NULL;
    if (!pt_sdr_claim_writer(t)) { leave(s); return NULL; }
    /* Explicit scalar reset avoids an implicit hosted memset. */
    s->job=j; s->work=w; s->ctx=ctx; s->file=file; s->poison=0;
    s->seq=word(j); s->paired=word(ctx+0x294)==0; s->sync=(uint8_t)sync;
    s->stage=ptr(w+0x68c0); s->pay=0; s->pending=s->issued=s->marked=0;
    s->waited=s->copied=s->done=s->bad=s->boxed=0;
    s->nef_large=s->nef_small=0;
    if (s->paired && !sync) { s->nef_large=ptr(file+0x958); s->nef_small=ptr(file+0x940); }
    s->quality_args=s->args=s->out=s->status=0;
    s->token=t;
    return s;
}
static int owner(Shot *s,U j,U w,T t) {
    return s->token==t && s->work==w && s->job==j && ptr(w+0x18)==j &&
        s->ctx==ptr(j+0x710) && s->file==ptr(j+0x620) &&
        s->seq==word(j) && !byte(w+4) && valid(s);
}
static unsigned step(U ret,unsigned role,unsigned raw) {
    if (!raw && !role && (ret==SC_RET_MAIN || ret==SC_RET_SYNCR)) return 1;
    if (raw>1) return 0;
    if (ret==SC_RET_LARGE && role==2) return raw?4:2;
    if (ret==SC_RET_SMALL && role==1) return raw?5:3;
    return 0;
}
static int bind(Shot *s,U j,U args,unsigned n) {
    U src=ptr(args-16), out=ptr(args-8), status=ptr(args+0x30);
    U pool=ptr(j+(n==1?0x600:0x618));
    unsigned off=n==1?0x30:(n&1)?0x20:0x48;
    if (!pool || src!=pool+off || !out || !status || s->pending ||
        n!=s->issued+1u || (n>=4 && !s->paired) || (s->sync && n>1)) return 0;
    if (word(src)!=2 || word(src+4)!=1 || !ptr(src+24) || !ptr(src+32)) return 0;
    if (!s->sync && !s->stage) return 0;
    s->args=args; s->src=src; s->out=out; s->status=status;
    for (unsigned k=0;k<10;k++) s->desc[k]=word(src+4*k);
    s->size[n-1]=s->desc[4];
    s->pending=s->issued=(uint8_t)n; s->marked=s->waited=0;
    return 1;
}
/* ret comes from stock's saved LR, not the BL veneer. */
void pt_sc_prepare(U j,U args,unsigned role,unsigned raw,U ret,U w) {
    /* A stock request buffer can be reused before its writer retires.
     * Even a native/failed prepare supersedes its previous quality claim.
     * Keep VUI, completion and file ownership independent of that claim. */
    T epoch=++prepare_epoch;
    for (unsigned i=0;i<N;i++) {
        U key=args;
        if (slots[i].quality_args==args)
            __atomic_compare_exchange_n((U *)&slots[i].quality_args,&key,0,0,
                                        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    }
    unsigned n=step(ret,role,raw);
    if (!n) return;
    T t=n==1?pt_sdr_job_token(j):pt_sdr_request(j);
    if (!t || !pt_sdr_token_valid(t)) return;
    U ctx=ptr(j+0x710), file=ptr(j+0x620);
    if (!file || !ctx || !w || ptr(w+0x18)!=j) return;
    Shot *s=n==1?reserve(t,j,w,ctx,file,ret==SC_RET_SYNCR):by_job(j);
    if (!s || (n!=1 && !enter(s,t))) return;
    if (!owner(s,j,w,t) || word(ctx+0x2fc)!=1 || byte(ctx+0x2ce) ||
        (!s->sync && ptr(w+0x68c0)!=s->stage) ||
        (word(ctx+0x294)!=0 && word(ctx+0x294)!=3) || !bind(s,j,args,n)) s->bad=1;
    else if (n==1) {
        /* Publish under busy, then check for another prepare that may
         * have passed the invalidation scan before publication. */
        s->quality_args=args;
        if (prepare_epoch!=epoch) s->quality_args=0;
    }
    leave(s);
}
static Shot *lookup(U a,U out) {
    Shot *match=NULL;
    for (unsigned i=0;i<N;i++) {
        Shot *s=slots+i;
        T t=s->token;
        if (!t || s->args!=a || s->out!=out || !enter(s,t)) continue;
        if (!s->pending || s->args!=a || s->out!=out) { leave(s); continue; }
        if (match) {
            match->bad=s->bad=1;
            leave(s); leave(match);
            return NULL;
        }
        match=s;
    }
    return match;
}
/* The six C2.01 rate-control rows are indexed by (tier, size priority).
 * The encoder reads both the initial value and its retry floor. Keep the
 * original table, source descriptor and EXIF selection immutable. */
static const uint32_t sdr_steps[7][3] = {
    {0, 1, 1},  /* Ultra */
    {0, 2, 2}, {0, 3, 3},     /* Fine star / Fine */
    {0, 5, 5}, {0, 7, 7},     /* Normal star / Normal */
    {0, 9, 9}, {0, 11, 11}    /* Basic star / Basic */
};

static int main_budget(U ctrl, uint32_t size, unsigned tier, unsigned star,
                       int ultra, uint32_t fine[3]) {
    static const uint16_t coeff[2][3][3] = {
        {{1024,1331,819},{512,665,409},{256,332,204}},
        {{1536,1843,1228},{768,921,614},{384,460,307}}
    };
    const uint32_t width = size & 65535u, height = size >> 16;
    if (!width || !height || width > 6048u || height > 4032u || (width | height) & 1u)
        return 0;
    const uint64_t bytes = (uint64_t)width * height * 15u / 8u;
    int original = 1, already = 1;
    for (unsigned k = 0; k < 3; ++k) {
        uint32_t got = word(ctrl + k * 4u);
        uint32_t expected = (uint32_t)(bytes * coeff[star][tier][k] / 4096u);
        fine[k] = (uint32_t)(bytes * coeff[1][0][k] / 4096u);
        if (got != expected) original = 0;
        if (got != fine[k]) already = 0;
    }
    /* Only this shot's private controller may borrow the stock Fine-star
     * byte limits. A later lookup must never reset the retry state. */
    if (ultra && already) return 1;
    if (!original || (ultra && word(ctrl + 0x18))) return 0;
    return ultra ? 2 : 1;
}

const uint32_t *pt_sc_quality(const uint32_t *stock, U args, U ctrl) {
    T epoch = prepare_epoch;
    if (!stock || !args || !ctrl || ptr(ctrl + 0x10) != args ||
        word(args) || byte(args + 0x28)) return stock;
    unsigned tier = word(args + 0x14), star = word(args + 0x18);
    if (tier > 2u || star > 1u || word(args + 0x10) > 2u) return stock;
    unsigned expected = 8u + 4u * tier - 2u * star;
    if (stock[0] || stock[1] != expected || stock[2] != expected) return stock;
    /* No memory access via a cached descriptor. Match the live argument
     * before consulting the two preceding words of this specific request.
     * This optional lookup must never poison a busy writer. */
    for (unsigned i = 0; i < N; ++i) {
        Shot *s = slots + i;
        T t = s->token;
        if (!t || s->quality_args != args) continue;
        if (__atomic_test_and_set(&s->busy, __ATOMIC_ACQUIRE)) return stock;
        const uint32_t *row = stock;
        if (s->token == t && s->pending == 1u && s->issued == 1u && !s->bad &&
            s->args == args && s->src == ptr(args - 16) && s->out == ptr(args - 8) &&
            s->status == ptr(args + 0x30) && s->poison != t && pt_sdr_token_valid(t)) {
            int ultra = pt_sdr_is_ultra(t);
            uint32_t fine[3];
            int budget = main_budget(ctrl, s->desc[4], tier, star, ultra, fine);
            /* The controller is private to this stock call. Do all work
             * before rechecking the claim and committing the three limits. */
            if (budget && pt_sdr_token_valid(t) && s->token == t && s->poison != t &&
                s->quality_args == args && prepare_epoch == epoch) {
                if (budget == 2)
                    for (unsigned k = 0; k < 3; ++k) *(uint32_t *)(ctrl + k * 4u) = fine[k];
                row = sdr_steps[ultra ? 0u : (2u + 2u * tier - star)];
            }
        }
        leave(s);
        return row;
    }
    return stock;
}

void pt_sc_vui(U p,uint8_t *cfg) {
    if (!p || !cfg) return;
    Shot *s=lookup(ptr(p+0x90),ptr(p+0x98));
    if (!s) return;
    for (unsigned k=0;k<10;k++) if (word(p+0x38+4*k)!=s->desc[k]) s->bad=1;
    if (word(p+0x64)!=2 || word(p+0x68)!=1 ||
        cfg[56]!=9 || cfg[57]!=18 || cfg[58]!=9) s->bad=1;
    if (valid(s)) { cfg[56]=1; cfg[57]=13; cfg[58]=6; s->marked=1; }
    leave(s);
}
void pt_sc_wait(U j,unsigned rc) {
    Shot *s=by_job(j);
    if (!s || !enter(s,s->token)) return;
    if (s->job==j && s->pending && !s->sync) {
        if (!(rc&1u)) s->bad=1;
        else s->waited=1;
    }
    leave(s);
}
static void complete(Shot *s,int ok) {
    if (!ok || !s->marked || !valid(s)) s->bad=1;
    else s->done=s->pending;
    s->pending=0;
    s->quality_args=s->args=s->status=0;
}
void pt_sc_finish(U status) {
    for (unsigned i=0;i<N;i++) {
        Shot *s=slots+i;
        T t=s->token;
        if (!t || status!=s->status || !enter(s,t)) continue;
        if (s->pending && !s->sync && status==s->status)
            complete(s,s->waited && byte(status)==1);
        leave(s);
    }
}
void pt_sc_sync(U p,unsigned rc) {
    Shot *s=lookup(ptr(p+0x90),ptr(p+0x98));
    if (!s) return;
    if (s->sync) complete(s,!rc);
    leave(s);
}
static void copy_result(Shot *s,U src,unsigned n,unsigned rc) {
    int direct=s->sync || (n==3 && !s->paired) || n==5;
    if (!valid(s) || rc || n!=s->copied+1u || s->done<n ||
        src!=(direct?s->out:s->stage) || word(src+8)!=s->size[n-1]) s->bad=1;
    else s->copied=(uint8_t)n;
}
void pt_sc_copy(U src,U dst,unsigned rc,U raw_ret) {
    if (!src || !dst) return;
    for (unsigned i=0;i<N;i++) {
        Shot *s=slots+i;
        T t=s->token;
        if (!t) continue;
        unsigned n=0;
        if (!raw_ret) {
            U f=s->file;
            if (dst==f+0x1b8) n=1;
            else if (dst==f+0x758) n=2;
            else if (dst==f+0x578) n=3;
        } else if (raw_ret==SC_RET_RAW_LARGE && dst==s->nef_large) n=4;
        else if (raw_ret==SC_RET_RAW_SMALL && dst==s->nef_small) n=5;
        if (!n || !enter(s,t)) continue;
        if (n<=3 || (s->paired && !s->sync)) copy_result(s,src,n,rc);
        leave(s);
    }
}
static int ready(Shot *s) {
    unsigned n=s->sync?1:s->paired?5:3;
    return valid(s) && !s->pending && s->done==n && s->copied==n;
}
static int primary(Shot *s,U a) {
    if (ptr(a)!=s->file+0x1b8) return 0;
    if (s->sync) return !ptr(a+8) && !ptr(a+16);
    return ptr(a+8)==s->file+0x578 && ptr(a+16)==s->file+0x758;
}
extern void fx_z63_photo_tools_sdr_failed(uint32_t sequence);
static void cancel_work(U j,U w,T t) {
    *(volatile uint8_t *)(w+4)=1;
    if (t) fx_z63_photo_tools_sdr_failed(word(j));
}
/* Called only with the current writer's verified work, job and entry.
 * Abort via stock's per-work cancelled byte. Never edit output descriptors. */
T pt_sc_entry(U j,U w,U e,unsigned kind) {
    T t=pt_sdr_request(j);
    Shot *s=by_job(j);
    int ok=!t;
    if (s && s->file==ptr(j+0x620)) {
        ok=0;
        T selected=s->token;
        if (enter(s,selected)) {
            ok=owner(s,j,w,t) && ready(s) && ptr(e+0x50)==s->ctx &&
                ptr(e+0x58)==e && word(e+0x2b8)==kind;
            if (kind==3) {
                /* Every entry, including a retry at the same address, needs
                 * its own BMFF result and matching nclx. */
                if (s->boxed==1 || s->boxed==2) ok=0;
                s->boxed=0;
                s->pay=e+0x278;
                if (!primary(s,e)) ok=0;
            } else if (!(kind==1 && s->paired && ptr(e+8)==s->file+0x938 &&
                         ptr(e+16)==s->file+0x950)) ok=0;
            if (!ok) s->bad=1;
            leave(s);
        }
    }
    if (!ok) cancel_work(j,w,t);
    return ok?t:0;
}
/* Stock discards the return from SC_ENTRY in both callers. A failed second
 * BMFF call leaves boxed==3. Reject the whole work before any file handoff.
 * E+0x48 is the stock writer argument, not the encoder input. */
static int parts(U a) {
    unsigned count=*(const volatile uint16_t *)(a+0x228);
    U total=ptr(a+0x40), sum=0;
    /* The 0x1b0-byte vector starts with the header, followed by media. */
    if (count<2 || count>0x1b || !total || total!=word(a+0x22c)) return 0;
    for (unsigned i=0;i<count;i++) {
        U part=a+0x78+16*i;
        if (!ptr(part) || !word(part+8)) return 0;
        sum+=word(part+8);
    }
    return sum==total;
}
void pt_sc_entry_result(T t,U j,U w,U a,unsigned rc) {
    if (!t) return;
    Shot *s=by_job(j);
    int ok=0;
    if (s && enter(s,t)) {
        ok=rc && owner(s,j,w,t) && ready(s) && ptr(a+8)==s->ctx &&
            ptr(a+16)==a-0x48 && ptr(a+0x40);
        if (s->pay==a+0x230) ok=ok && s->boxed==3 && parts(a);
        else ok=ok && s->paired && word(a+0x270)==1;
        if (!ok) s->bad=1;
        leave(s);
    }
    if (!ok) cancel_work(j,w,t);
}
static Shot *payload(U p) {
    for (unsigned i=0;i<N;i++) if (slots[i].token && slots[i].pay==p) return slots+i;
    return NULL;
}
int pt_sc_box(U p,T *out) {
    *out=0;
    if (!p) return 0;
    Shot *s=payload(p);
    if (!s) {
        /* A blocked entry may already have cancelled this work. Do not
         * silently accept its main descriptor under a different payload. */
        U main=ptr(p);
        for (unsigned i=0;i<N;i++) {
            T key=slots[i].token;
            if (key && slots[i].file+0x1b8==main) {
                slots[i].poison=key;
                return 2;
            }
        }
        return 0;
    }
    T t=s->token;
    if (!enter(s,t)) return 2;
    int ok=s->pay==p && s->boxed!=2 && ready(s) && primary(s,p);
    if (ok) { *out=t; s->boxed=2; }
    else s->bad=1;
    leave(s);
    return ok?0:2;
}
void pt_sc_nclx(U p,U main,uint16_t *col) {
    if (!p || !col) return;
    Shot *s=payload(p);
    if (!s || !enter(s,s->token)) return;
    if (s->boxed==2 && s->pay==p && ready(s) && main==s->file+0x1b8 && primary(s,p) &&
        col[0]==9 && col[1]==18 && col[2]==9 && byte((U)col+6)==1) {
        col[0]=1; col[1]=13; col[2]=6; s->boxed=1;
    } else s->bad=1;
    leave(s);
}
unsigned pt_sc_check(U p,T t,unsigned rc) {
    if (!t) return rc;
    Shot *s=payload(p);
    if (!s || !enter(s,t)) return 2;
    int ok=s->pay==p && s->boxed==1 && ready(s) && !rc;
    if (ok) s->boxed=3;
    if (!ok) s->bad=1;
    leave(s);
    return ok?0:rc?rc:2;
}
/* Optional pre-delivery audit. Only use for a job with an ISP token. */
int pt_sdr_codec_ready(T token) {
    if (!token) return 0;
    for (unsigned i=0;i<N;i++) {
        Shot *s=slots+i;
        if (s->token!=token || !enter(s,token)) continue;
        int ok=s->boxed==3 && ready(s);
        leave(s);
        return ok;
    }
    return 0;
}
/* Detach just before stock releases the descriptor. A new owner cannot
 * reuse the protected fields while a previous consumer is still active. */
T pt_sc_detach(U file) {
    for (unsigned i=0;i<N;i++) {
        Shot *s=slots+i;
        T t=s->token;
        if (t && s->file==file &&
            __atomic_compare_exchange_n((T *)&s->token,&t,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            return t;
    }
    return 0;
}

/* The allocator just cleared a context. Drop the exact old owner even if
 * a cancelled work never reached its descriptor release callback. */
void pt_sc_forget(T token) {
    if (!token) return;
    for (unsigned i=0;i<N;i++) {
        T key=token;
        if (slots[i].token==key &&
            __atomic_compare_exchange_n((T *)&slots[i].token,&key,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            return;
    }
}
