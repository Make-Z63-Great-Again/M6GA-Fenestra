"""Exercise the packed loader with short reads, interruption and bad payloads."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

DRIVER = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "fenestra_module.h"
#include "fenestra_resources.h"
#include "port_bootpkg.h"

enum { V1_BYTES = 256 + 98304, TWO_MIB = 2 * 1024 * 1024 };
static unsigned char file_data[TWO_MIB + 4096];
static unsigned file_bytes = 49152;
static unsigned reads, file_pos, closes, cancel_at, polls, allocs, close_error, hashed;
static unsigned alloc_limit = UINT32_MAX, short_read, open_count, peak_request;
static unsigned seeks, seek_error, read_start, read_end, transferred, fail_size;
static int fx_card_port_boot_aborted(void) { return ++polls >= cancel_at; }
static int legacy;
static char fx_port_active_drive(void) { return 'B'; }
static int32_t mock_open(const char *p, unsigned f, unsigned a) {
    if (legacy && !strcmp(p, "B:\\FENESTRA\\BOOTPKG.BIN")) return (int32_t)0x80000010;
    assert(!strcmp(p, legacy ? "B:\\FENESTRA\\PLUGINS\\BOOTPKG.BIN" : "B:\\FENESTRA\\BOOTPKG.BIN"));
    ++open_count; file_pos = 0; return 1;
}
static unsigned mock_close(int32_t fd) { ++closes; return close_error; }
static uint32_t mock_seek(int32_t fd, int64_t off, uint32_t whence, uint64_t *result) {
    assert(fd == 1 && (whence == FX_SEEK_SET || (whence == FX_SEEK_END && !off)));
    ++seeks;
    if (seek_error == 1) return 0;
    file_pos = whence == FX_SEEK_END ? file_bytes : (unsigned)off;
    *result = seek_error == 2 ? (uint64_t)file_pos + (UINT64_C(1) << 32) : file_pos;
    return 1;
}
static FxNamedBinding binding = {.name="camera.card.seek64", .kind=FX_BIND_FUNCTION,
                                .abi=FX_CALL_U64_8, .address=(uintptr_t)mock_seek};
static const FxPlatform *fx_port_platform(void) {
    static const FxPlatform platform = {.count=1, .bindings=&binding};
    return &platform;
}
static unsigned mock_read(int32_t fd, void *dst, unsigned n, unsigned *got) {
    ++reads;
    assert(n <= 32768 || n == 40001 || n == 35001 || n == 35225 || n == 78786 ||
           (file_pos == read_start && n == file_bytes - read_start && n <= TWO_MIB));
    assert(file_pos <= file_bytes && !((uintptr_t)dst & 511u));
    if (read_end) assert(file_pos >= read_start && file_pos <= read_end && n <= read_end - file_pos);
    if (short_read && n > short_read) n = short_read;
    if (n > file_bytes - file_pos) n = file_bytes - file_pos;
    memcpy(dst, file_data + file_pos, n); file_pos += n; *got = n; transferred += n;
    return 0;
}
static void *fx_port_allocate(unsigned bytes) {
    if (bytes > alloc_limit || bytes == fail_size) return NULL;
    if (bytes > peak_request) peak_request = bytes;
    ++allocs; return malloc(bytes);
}
static void fx_port_release(void *p) { --allocs; free(p); }
static void fx_port_module_file_path(char *p, unsigned n, const char *file) {
    assert(legacy); strcpy(p, "B:\\FENESTRA\\PLUGINS\\BOOTPKG.BIN");
}
static void fx_port_module_dir_path(char *p, unsigned n) { *p = 0; }
static unsigned fx_port_card_dir_open(const char *p, int32_t *fd) { abort(); }
static unsigned fx_port_card_dir_next(int32_t fd, void *p) { abort(); }
static void fx_port_decode_module_dirent_name(void *p, char *d, unsigned n) { abort(); }
int fx_service_name(const char *p, unsigned n, int file) { return *p != 0; }
static void counted(const void *data, size_t n, uint8_t digest[32]) {
    hashed += n; fx_sha256(data, n, digest);
}
#define fx_sha256 counted
#define FENESTRA_PORT_STATE_H
#define FX_BOOTPKG_SESSION_TEST 1
#define FX_CARD_PORT_INPUTS 1
#define FX_PORT_FN(a,t) (a)
#define FX_PORT_CARD_READ mock_read
#define FX_PORT_CARD_CLOSE mock_close
#define FX_PORT_CARD_DIR_CLOSE mock_close
#define fx_port_card_open mock_open
#include "port_bootpkg.c"
#undef fx_sha256

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void module(uint8_t *p, unsigned bytes) {
    memset(p, 0, 128); memcpy(p, "FENESTRA", 8);
    put32(p+8, 2); put32(p+12, 128); put32(p+16, FX_ABI); put32(p+20, FX_ISA_AARCH64);
    memcpy(p+24, fx_module_portable_identity, 32);
    put32(p+88, bytes); put32(p+92, 4096); put32(p+100, 1); put32(p+116, FX_MODULE_ENTRY_SERVICES);
}

enum { MENU = 128+3*128, ROWS = MENU+24, PREFIX = ROWS+3*384 };
static const uint8_t identity[32] = {42};

static void seal_directory(void) {
    put32(file_data+MENU+20, fx_card_payload_crc32(file_data+ROWS, PREFIX-ROWS));
    fx_sha256(file_data+128, PREFIX-128, file_data+72);
}

static void make_static(unsigned middle) {
    uint32_t h[] = {2,128,3,128,384,0,4,0}, sizes[] = {35001,middle,701};
    memset(file_data, 0, sizeof(file_data));
    memcpy(file_data, "FXBPKG02", 8); memcpy(file_data+8,h,sizeof(h)); memcpy(file_data+40,identity,32);
    put32(file_data+116,MENU); put32(file_data+120,PREFIX-MENU);
    memcpy(file_data+MENU,"FXMC02",6); put32(file_data+MENU+8,2); put32(file_data+MENU+12,3);
    file_bytes = PREFIX;
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t *e = file_data+128+i*128, *row = file_data+ROWS+i*384;
        e[0] = row[0] = (uint8_t)"zab"[i];
        memcpy(row+16, "org.x", 5); row[21] = row[53] = (uint8_t)('0'+i);
        memcpy(row+48, "gate_", 5);
        put32(row+80, i ? 18+i : 1); put32(row+84, (uint32_t)-4); put32(row+88, i == 1 ? 3 : 1);
        row[92] = row[140] = row[188] = row[284] = 'A';
        put32(e+32,file_bytes); put32(e+36,sizes[i]);
        assert(file_bytes+sizes[i] <= sizeof(file_data));
        module(file_data+file_bytes,sizes[i]); file_data[file_bytes+sizes[i]-1] = (uint8_t)(7+i);
        fx_sha256(file_data+file_bytes,sizes[i],e+64);
        file_bytes += (sizes[i]+3u)&~3u;
    }
    put32(file_data+28,file_bytes); seal_directory();
    read_start = 0; read_end = PREFIX; transferred = hashed = peak_request = seeks = 0;
}

static void sparse_reads(void) {
    FxBootPkg p; FxFileObserver obs = {0}; FxDiscoveredModule m;
    make_static(51019); /* Middle entry exceeds the largest available allocation. */
    file_data[fx_bootpkg_rd_u32(file_data+256+32)+200] ^= 1; /* Corrupt a disabled, always_keep entry. */
    short_read = 113; alloc_limit = 40000;
    assert(fx_port_bootpkg_load(&p,identity,obs) == FX_OK);
    assert(p.static_gates && p.count == 3 && !p.raw && !p.window && !p.raw_bytes);
    assert(seeks == 1 && transferred == PREFIX && hashed == PREFIX-128);
    assert(peak_request == 32768+511 && !memcmp(p.menu_rows,file_data+ROWS,3*384));
    const uint8_t *rows = p.menu_rows;
    assert(!fx_port_bootpkg_entry_data(&p,1,NULL));
    assert(fx_port_bootpkg_advance(&p,3) == FX_ARGUMENT);
    for (unsigned k = 0; k < 3; ++k) {
        unsigned i = k == 1 ? 0 : 2;
        const FxBootPkgEntry *e = p.entries+i;
        read_start = e->offset; read_end = read_start+e->size;
        assert(fx_port_bootpkg_advance(&p,i) == FX_OK);
        unsigned n;
        const uint8_t *data = fx_port_bootpkg_entry_data(&p,i,&n);
        assert(data && n == e->size && !memcmp(data,file_data+read_start,n));
        assert(!fx_port_bootpkg_entry_data(&p,2-i,NULL));
        assert(fx_port_bootpkg_preflight(&p,i,identity,FX_SDK_CAPS,&m) == FX_OK && m.preflight_only);
        assert(fx_port_bootpkg_advance(&p,i) == FX_OK && seeks == 2+k);
        assert(rows == p.menu_rows && !memcmp(rows,file_data+ROWS,3*384));
    }
    assert(transferred == PREFIX+2*701+35001 && p.position == transferred && hashed == transferred-128);
    assert(peak_request == 35001);
    assert(fx_port_bootpkg_finish(&p) == FX_OK && !memcmp(rows,file_data+ROWS,3*384));
    uint8_t *pending = p.raw; p.raw = NULL;
    fx_port_bootpkg_release(&p);
    assert(!p.menu_rows && allocs == 1 && !memcmp(pending,file_data+read_start,701));
    fx_port_release(pending);
    assert(!allocs && open_count == closes);
    short_read = 0; alloc_limit = UINT32_MAX;
}

static void batched_reads(void) {
    FxBootPkg p;
    /* An enabled run larger than 64 KiB fits the 80 KiB staging window. */
    make_static(43782);
    assert(fx_port_bootpkg_load(&p,identity,(FxFileObserver){0}) == FX_OK);
    p.launch = 3; p.reads = p.seeks = 0;
    read_start = PREFIX; read_end = PREFIX + 78786;
    assert(fx_port_bootpkg_advance(&p,0) == FX_OK && fx_port_bootpkg_advance(&p,1) == FX_OK);
    assert(p.reads == 1 && p.seeks == 1 && transferred == read_end);
    assert(hashed == PREFIX-128+35001+43782 && !fx_port_bootpkg_entry_data(&p,2,NULL));
    fx_port_bootpkg_release(&p);
    assert(!allocs && open_count == closes);
    for (unsigned mode = 0; mode < 6; ++mode) {
        make_static(mode == 5 ? 51019 : 221);
        assert(fx_port_bootpkg_load(&p,identity,(FxFileObserver){0}) == FX_OK);
        p.launch = mode == 1 ? 5 : 3;
        read_start = PREFIX;
        read_end = PREFIX + (mode == 1 || mode == 3 || mode == 5 ? 35001 : 35225);
        if (mode == 2) file_data[read_end-1] ^= 1;
        if (mode == 3) alloc_limit = 35001;
        if (mode == 4) short_read = 113;
        p.reads = p.seeks = 0;
        assert(fx_port_bootpkg_advance(&p,0) == (mode == 2 ? FX_INTEGRITY : FX_OK));
        assert(p.seeks == 1 && transferred == read_end && !fx_port_bootpkg_entry_data(&p,2,NULL));
        if (mode != 3 && mode != 4) assert(p.reads == 1);
        if (mode == 2) {
            assert(!p.raw_bytes && !fx_port_bootpkg_entry_data(&p,0,NULL));
            assert(!fx_port_bootpkg_entry_data(&p,1,NULL));
        } else {
            assert(!memcmp(fx_port_bootpkg_entry_data(&p,0,NULL),file_data+PREFIX,35001));
            if (mode == 0 || mode == 4) {
                assert(fx_port_bootpkg_advance(&p,1) == FX_OK && p.seeks == 1);
                assert(!memcmp(fx_port_bootpkg_entry_data(&p,1,NULL),file_data+PREFIX+35004,221));
                assert(hashed == PREFIX-128+35001+221);
            } else assert(!fx_port_bootpkg_entry_data(&p,1,NULL));
        }
        fx_port_bootpkg_release(&p);
        assert(!allocs && open_count == closes);
        short_read = 0; alloc_limit = UINT32_MAX;
    }
}

static void reopen_static(void) {
    FxBootPkg p;
    FxFileObserver obs = {0};
    uint8_t saved[128];
    make_static(701);
    put32(file_data+ROWS+380,1); put32(file_data+ROWS+384+380,2); seal_directory();
    memcpy(saved,file_data,128);
    assert(fx_port_bootpkg_reopen(&p,identity,obs,saved)==FX_OK);
    assert(transferred==PREFIX && !p.raw);
    read_start=p.entries[2].offset; read_end=read_start+p.entries[2].size;
    assert(fx_port_bootpkg_advance(&p,2)==FX_OK && transferred==PREFIX+701);
    fx_port_bootpkg_release(&p);
    read_start=0; read_end=128; transferred=0;
    file_data[ROWS+92]='B'; seal_directory();
    assert(fx_port_bootpkg_reopen(&p,identity,obs,saved)==FX_STALE && transferred==128);
    memcpy(file_data,saved,128); read_end=PREFIX;
    assert(fx_port_bootpkg_reopen(&p,identity,obs,saved)==FX_INTEGRITY);
    assert(!allocs && open_count==closes);
}

static void rejected(FxResult expected) {
    FxBootPkg p;
    assert(fx_port_bootpkg_load(&p,identity,(FxFileObserver){0}) == expected);
    assert(p.static_gates && !p.raw && !p.menu_rows && !p.directory && !p.count);
    assert(!allocs && open_count == closes);
    fx_port_bootpkg_release(&p);
    assert(p.static_gates);
}

static unsigned make_font(unsigned body) {
    make_static(221);
    memmove(file_data+PREFIX+32, file_data+PREFIX, file_bytes-PREFIX);
    for (unsigned i=0; i<3; ++i) {
        uint8_t *off = file_data+128+i*128+32;
        put32(off, fx_bootpkg_rd_u32(off)+32);
    }
    unsigned start = file_bytes+32;
    unsigned size = body ? body-(start-PREFIX-32) : 40001;
    file_bytes = start+size;
    put32(file_data+28,file_bytes); put32(file_data+32,12); put32(file_data+124,size);
    memset(file_data+start, 67, size);
    fx_sha256(file_data+start,size,file_data+PREFIX);
    fx_sha256(file_data+128,PREFIX+32-128,file_data+72);
    read_end = PREFIX+32;
    return start;
}

static void static_font(void) {
    FxBootPkg p;
    _Alignas(512) static uint8_t dst[40001];
    unsigned start = make_font(0);
    file_data[PREFIX] ^= 1; rejected(FX_INTEGRITY); file_data[PREFIX] ^= 1;
    put32(file_data+124,UINT32_MAX); rejected(FX_BOUNDS);
    put32(file_data+124,sizeof(dst)+1); rejected(FX_BOUNDS);
    put32(file_data+124,sizeof(dst));
    unsigned opens = open_count;
    assert(fx_port_bootpkg_load(&p,identity,(FxFileObserver){0}) == FX_OK);
    read_start = start; read_end = file_bytes;
    unsigned before = reads;
    assert(fx_port_bootpkg_read_asset(&p,dst,sizeof(dst)) == FX_OK);
    assert(reads == before+1 && !memcmp(dst,file_data+start,sizeof(dst)));
    assert(p.position == PREFIX+32+sizeof(dst) && !p.raw && open_count == opens+1);
    short_read = 113;
    assert(fx_port_bootpkg_read_asset(&p,dst,sizeof(dst)) == FX_OK);
    short_read = 0; file_data[start] ^= 1;
    assert(fx_port_bootpkg_read_asset(&p,dst,sizeof(dst)) == FX_OK);
    assert(fx_bootpkg_verify_digest(dst,sizeof(dst),p.directory+PREFIX) == FX_INTEGRITY);
    cancel_at = polls+1;
    assert(fx_port_bootpkg_read_asset(&p,dst,sizeof(dst)) == FX_INTERRUPTED);
    cancel_at = UINT32_MAX;
    fx_port_bootpkg_release(&p);
    assert(!allocs && open_count == closes);
}

static void preload(void) {
    FxBootPkg p;
    enum { FULL, SHORT, DAMAGED, OVER, LOW, OFF, CANCEL, CLOSE, SEEK };
    for (unsigned mode = FULL; mode <= SEEK; ++mode) {
        unsigned font = make_font(mode == FULL ? TWO_MIB : mode == OVER ? TWO_MIB+1 : 0);
        assert(fx_port_bootpkg_load(&p,identity,(FxFileObserver){0}) == FX_OK);
        p.launch = mode == OFF ? 0 : 5;
        read_start = p.directory_bytes; read_end = file_bytes;
        file_data[p.entries[1].offset+200] ^= 1; /* Disabled. */
        if (mode == DAMAGED) file_data[p.entries[0].offset+200] ^= 1;
        if (mode == LOW) alloc_limit = 40000;
        if (mode == SHORT) short_read = 8191;
        if (mode == CANCEL) cancel_at = polls+1;
        close_error = mode == CLOSE; seek_error = mode == SEEK;
        FxResult r = fx_port_bootpkg_preload(&p);
        short_read = close_error = seek_error = 0; cancel_at = alloc_limit = UINT32_MAX;
        if (mode >= CANCEL) {
            assert(r == (mode == CANCEL ? FX_INTERRUPTED : mode == CLOSE ? FX_CLOSE : FX_IO));
            assert(!p.raw);
        } else if (mode >= OVER) {
            assert(r == FX_OK && !p.raw && transferred == read_start && p.fd >= 0);
            if (mode != OFF) assert(fx_port_bootpkg_advance(&p,0) == FX_OK);
        } else {
            assert(r == FX_OK && p.fd < 0 && !p.bounce_raw && p.position == file_bytes);
            assert(p.seeks == 1 && (mode == SHORT ? p.reads > 1 : p.reads == 1));
            unsigned before = reads;
            assert(!fx_port_bootpkg_entry_data(&p,0,NULL));
            assert(fx_port_bootpkg_advance(&p,0) == (mode == DAMAGED ? FX_INTEGRITY : FX_OK));
            assert(!!fx_port_bootpkg_entry_data(&p,0,NULL) == (mode != DAMAGED));
            assert(fx_port_bootpkg_advance(&p,1) == FX_STATE && !fx_port_bootpkg_entry_data(&p,1,NULL));
            assert(fx_port_bootpkg_advance(&p,2) == FX_OK);
            assert(!memcmp(fx_port_bootpkg_entry_data(&p,2,NULL),file_data+p.entries[2].offset,701));
            memset(file_data+font,0,p.asset_bytes);
            assert(fx_port_bootpkg_read_asset(&p,file_data+font,p.asset_bytes) == FX_OK);
            assert(fx_bootpkg_verify_digest(file_data+font,p.asset_bytes,p.directory+PREFIX) == FX_OK);
            assert(reads == before);
        }
        fx_port_bootpkg_release(&p);
        assert(!allocs && open_count == closes);
    }
}

static void invalid_directory(void) {
    FxBootPkg p;
    make_static(221);
    assert(fx_port_bootpkg_parse(file_data,file_bytes,identity,&p) == FX_OK);
    assert(p.static_gates && p.menu_rows == file_data+ROWS && fx_port_bootpkg_entry_data(&p,0,NULL) == file_data+PREFIX);
    p.entries[0].stem[0] = 'b';
    assert(!fx_port_bootpkg_entry_data(&p,0,NULL) && fx_port_bootpkg_advance(&p,0) == FX_INTEGRITY);
    p.entries[0].stem[0] = 'z';
    file_data[PREFIX+200] ^= 1;
    assert(!fx_port_bootpkg_entry_data(&p,0,NULL));
    file_data[PREFIX+200] ^= 1;
    fx_port_bootpkg_release(&p);
    /* Recompute both checksums after each mutation so the field checks must reject it. */
    const unsigned fields[] = {0,8,12,16,20,24,28,32,36,40,104,112,116,120,124,
        128+32,128+40,128+44,128+48,128+56,128+96,256+32,384+36,
        MENU, MENU+6, MENU+8, MENU+12, MENU+16, ROWS, ROWS+15, ROWS+23, ROWS+80,
        ROWS+88, ROWS+139, ROWS+144, ROWS+283, ROWS+288, ROWS+381};
    for (unsigned i=0; i<sizeof(fields)/sizeof(*fields); ++i) {
        unsigned off = fields[i];
        file_data[off] ^= 1; seal_directory();
        assert(fx_port_bootpkg_parse(file_data,file_bytes,identity,&p) != FX_OK);
        assert(p.static_gates && !p.menu_rows && !p.count);
        file_data[off] ^= 1;
    }
    put32(file_data+ROWS+380,6); seal_directory(); rejected(FX_INTEGRITY);
    put32(file_data+ROWS+380,0);
    seal_directory(); file_data[72] ^= 1; rejected(FX_INTEGRITY);
    file_data[MENU+20] ^= 1; fx_sha256(file_data+128,PREFIX-128,file_data+72); rejected(FX_INTEGRITY);
    seal_directory();
    for (unsigned off = 16; off <= 48; off += 32) {
        memcpy(file_data+ROWS+384+off,file_data+ROWS+off,32); seal_directory(); rejected(FX_INTEGRITY);
        file_data[ROWS+384+off+5] = '1';
    }
    file_data[ROWS] = 'a'; file_data[ROWS+384] = 'z'; seal_directory(); rejected(FX_INTEGRITY);
    make_static(221);
    put32(file_data+ROWS+80, 6); seal_directory(); rejected(FX_INTEGRITY);
    put32(file_data+ROWS+80, 4); put32(file_data+128+32, PREFIX+4); seal_directory(); rejected(FX_BOUNDS);
    make_static(221); file_bytes++; rejected(FX_BOUNDS);
    file_bytes -= 2; rejected(FX_BOUNDS);
    file_bytes = 8; rejected(FX_BOUNDS);
}

static void static_failures(void) {
    FxBootPkg p; FxFileObserver obs = {0};
    make_static(221); /* Even a small package must not go through the snapshot path. */
    fail_size = 32768+511; rejected(FX_BUDGET);
    fail_size = PREFIX; rejected(FX_BUDGET); fail_size = 0;
    binding.abi = FX_CALL_BYTES; rejected(FX_CAPABILITY); binding.abi = FX_CALL_U64_8;
    seek_error = 1; rejected(FX_IO); seek_error = 2; rejected(FX_BOUNDS); seek_error = 0;
    assert(fx_port_bootpkg_load(&p,identity,obs) == FX_OK && !p.raw);
    read_start = PREFIX; read_end = PREFIX+35001;
    unsigned before = transferred;
    seek_error = 2; assert(fx_port_bootpkg_advance(&p,0) == FX_IO); seek_error = 0;
    fail_size = 35001; assert(fx_port_bootpkg_advance(&p,0) == FX_BUDGET); fail_size = 0;
    cancel_at = polls+1; assert(fx_port_bootpkg_advance(&p,0) == FX_INTERRUPTED); cancel_at = UINT32_MAX;
    assert(transferred == before && !p.raw);
    file_data[read_end-1] ^= 1;
    assert(fx_port_bootpkg_advance(&p,0) == FX_INTEGRITY && !fx_port_bootpkg_entry_data(&p,0,NULL));
    file_data[read_end-1] ^= 1;
    assert(fx_port_bootpkg_advance(&p,0) == FX_OK);
    close_error = 1; assert(fx_port_bootpkg_finish(&p) == FX_CLOSE); close_error = 0;
    fx_port_bootpkg_release(&p);
    for (unsigned native=0; native<2; ++native) {
        make_static(221);
        if (native) { put32(file_data+PREFIX+8,4); put32(file_data+PREFIX+116,FX_MODULE_ENTRY_NATIVE); }
        else memcpy(file_data+PREFIX+24,identity,32);
        fx_sha256(file_data+PREFIX,35001,file_data+128+64); seal_directory();
        assert(fx_port_bootpkg_load(&p,identity,obs) == FX_OK);
        read_start = PREFIX; read_end = PREFIX+35001;
        assert(fx_port_bootpkg_advance(&p,0) == FX_CAPABILITY && !fx_port_bootpkg_entry_data(&p,0,NULL));
        fx_port_bootpkg_release(&p);
    }
    assert(!allocs && open_count == closes);
}

int main(void) {
    uint32_t hdr[] = {1, 128, 1, 128, 128, file_bytes}, entry[] = {256, file_bytes-256};
    memcpy(file_data, "FXBPKG01", 8); memcpy(file_data+8, hdr, sizeof(hdr));
    uint8_t saved[FX_BOOTPKG_HEADER_BYTES] = {0};
    assert(!package_changed(saved, NULL) && !package_changed(saved, file_data));
    assert(!package_changed(saved, file_data) && package_changed(saved, NULL));
    file_data[72]++;
    assert(package_changed(saved, file_data) && !hashed && !reads);
    file_data[72]--;
    memcpy(file_data+128, "test", 4); memcpy(file_data+160, entry, sizeof(entry));
    module(file_data+256, file_bytes-256);
    memset(file_data+192, 7, 32); /* Untrusted in-band digests are not package pins. */
    FxBootPkg out; FxFileObserver obs = {0}; FxDiscoveredModule m;
    cancel_at = 1;
    assert(fx_port_bootpkg_load(&out, file_data+40, obs) == FX_INTERRUPTED && !open_count && !closes);
    polls = 0;
    cancel_at = 3;
    assert(fx_port_bootpkg_load(&out, file_data+40, obs) == FX_INTERRUPTED);
    assert(!out.raw && !allocs && closes == 1 && reads < 4);
    cancel_at = UINT32_MAX; polls = 0; hashed = 0;
    uint8_t module_id[32] = {1};
    assert(fx_port_bootpkg_load(&out, module_id, obs) == FX_INTEGRITY);
    assert(!out.raw && !allocs && closes == 2 && !hashed);
    assert(fx_port_bootpkg_load(&out, file_data+40, obs) == FX_OK);
    assert(!hashed && out.count == 1 && file_pos == file_bytes);
    assert(fx_port_bootpkg_preflight(&out, 0, module_id, 0, &m) == FX_OK);
    assert(m.preflight_only && !m.digest[0]);
    assert(!strcmp(m.id, "test") && !memcmp(m.id, out.entries[0].stem, sizeof(m.id)));
    fx_port_bootpkg_release(&out);
    cancel_at = 1; polls = 0;
    assert(fx_port_bootpkg_parse(file_data, file_bytes, file_data+40, &out) == FX_INTERRUPTED);
    cancel_at = UINT32_MAX; file_data[160] = 1;
    assert(fx_port_bootpkg_load(&out, file_data+40, obs) == FX_BOUNDS);
    close_error = 1; cancel_at = 3; polls = 0;
    assert(fx_port_bootpkg_load(&out, file_data+40, obs) == FX_CLOSE);
    assert(!out.raw && !allocs && closes == 5);
    /* Force bounded reads with a file larger than the largest free block. */
    close_error = 0; cancel_at = UINT32_MAX; short_read = 8191; peak_request = 0;
    alloc_limit = 40000; hashed = 0; file_bytes = V1_BYTES;
    memset(file_data+128, 0, file_bytes-128);
    uint32_t hdr4[] = {1,128,4,128,512,file_bytes,4};
    memcpy(file_data+8,hdr4,sizeof(hdr4));
    uint32_t menu = file_bytes-24, menu_size = 24;
    memcpy(file_data+116,&menu,4); memcpy(file_data+120,&menu_size,4);
    memcpy(file_data+menu,"FXMC01",6);
    for (uint32_t i = 0; i < 4; ++i) {
        unsigned char *p = file_data+128*(i+1);
        p[0] = (uint8_t)('a'+i);
        uint32_t span[] = {640+24004*i,24001};
        memcpy(p+32,span,sizeof(span));
        memset(file_data+span[0],10+(int)i,span[1]);
        module(file_data+span[0],span[1]);
        fx_sha256(file_data+span[0],span[1],p+64);
    }
    fx_sha256(file_data+128,file_bytes-128,file_data+72);
    unsigned before = open_count;
    assert(fx_port_bootpkg_load(&out,file_data+40,obs)==FX_OK);
    assert(!hashed && out.count==4 && peak_request <= alloc_limit && out.position == 640 && file_pos == 128+short_read);
    for (uint32_t i = 0; i < 4; ++i) {
        assert(fx_port_bootpkg_advance(&out,i)==FX_OK);
        assert(fx_port_bootpkg_preflight(&out,i,module_id,0,&m)==FX_OK);
        const uint8_t *data=fx_port_bootpkg_entry_data(&out,i,NULL);
        assert(m.bytes==24001 && data && data[128]==10+i && data[24000]==10+i);
        assert(m.preflight_only && !m.digest[0]);
        if(i) assert(!fx_port_bootpkg_entry_data(&out,i-1,NULL));
    }
    assert(open_count == before + 1 && out.position == 640+24004*3+24001 && !hashed);
    assert(fx_port_bootpkg_finish(&out)==FX_OK);
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
    short_read = 0; reads = 0;
    assert(fx_port_bootpkg_load(&out,file_data+40,obs)==FX_OK && reads==2);
    for (uint32_t i=0; i<4; ++i) {
        assert(fx_port_bootpkg_advance(&out,i)==FX_OK);
        assert(!memcmp(fx_port_bootpkg_entry_data(&out,i,NULL),file_data+640+24004*i,24001));
    }
    assert(reads==4 && allocs==2 && !seeks);
    assert(fx_port_bootpkg_advance(&out,0)==FX_OK && reads==5);
    assert(!memcmp(fx_port_bootpkg_entry_data(&out,0,NULL),file_data+640,24001));
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
    legacy = 1;
    file_bytes = 800;
    assert(fx_port_bootpkg_load(&out,file_data+40,obs)==FX_OK);
    assert(fx_port_bootpkg_advance(&out,0)==FX_BOUNDS);
    fx_port_bootpkg_release(&out);
    assert(!allocs && open_count==closes); file_bytes = V1_BYTES;
    assert(fx_port_bootpkg_load(&out,file_data+40,obs)==FX_OK);
    assert(fx_port_bootpkg_advance(&out,0)==FX_OK);
    cancel_at=polls+1;
    assert(fx_port_bootpkg_advance(&out,1)==FX_INTERRUPTED);
    close_error=1; assert(fx_port_bootpkg_finish(&out)==FX_CLOSE);
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
    legacy = close_error = 0; cancel_at = UINT32_MAX;
    sparse_reads();
    batched_reads();
    reopen_static();
    static_font();
    preload();
    invalid_directory();
    static_failures();
}
'''


class BootPackageTests(unittest.TestCase):
    def test_container_and_wlm_target_different_identities(self):
        loader = (ROOT / 'src/platform/common/port_loader.c').read_text(encoding='utf8')
        self.assertIn('fx_port_bootpkg_load(&bootpkg, platform->identity,', loader)
        self.assertIn('fx_port_bootpkg_preflight(pkg, i, platform->module_identity,', loader)

    def test_cancel_and_verify(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'test.c'
            src.write_text(DRIVER, encoding='ascii')
            exe = src.with_suffix('.exe')
            subprocess.run([cc, '-std=c11', '-Iinclude', '-Isrc/platform/common', str(src),
                            'src/sha256.c', 'src/memory.c', 'src/card_payload.c', 'src/module.c',
                            '-o', str(exe)], cwd=ROOT, check=True)
            subprocess.run([str(exe)], check=True, timeout=10)
