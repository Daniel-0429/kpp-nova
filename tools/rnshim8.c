// S1.2-r5 — rnshim7.so: rnshim6 + BASE-class vtable source + pure-virt no-op.
//
// DIFF vs rnshim6.c (vtable SOURCE change + 3 extra slot overrides):
//   1. setup_stub() also resolves the exported base vtable symbol
//        _ZTVN11reactNative12nativeModule12NativeModuleE
//      and keeps the installable pointer:
//        g_base_vptr = (void **)((char *)sym + 8);  // +8 = offset-to-top+RTTI
//      (the NativeModule ctor installs GOT(sym)+8, i.e. slot0 == sym+8, which
//      is the same shape as a real module's RAM vptr).
//   2. make_stub_module() copies its 16 slots from g_base_vptr when available
//      and falls back to the first real module's vtable otherwise. It logs
//        rnshim7: VTABLESRC base|real-module base=%p real=%p
//      so the log always says which source was used.
//   3. slots 3/4/5 (pure virtual on the base) are replaced by a local no-op
//      whenever their value is this build's pure-virtual address, so a call
//      that would reach __cxa_pure_virtual returns instead of aborting:
//        rnshim7: PURE->noop at slot N (was 0x........)
//      Slots 7/9 are overridden exactly as in rnshim6 (plain ARM addresses —
//      no thumb bit: this .so is ARM mode, EABI5 flags 0x5000200).
//
// WHY: rnshim6 died in libKSDKModule.so+0x4764 with lr on the stack. The
// vtable copied there belonged to a KSDK-DERIVED module whose slots fall
// through to KSDK code that dereferences subclass fields our flat stub does
// not have. Starting from the BASE vtable keeps every slot inside base /
// libReactNative code, which only touches the fields we actually model.
//
// SLOTDIFF keeps its tag but now compares our table against the SAME source
// used, so with the base source expect diffs = 2 (slots 7/9) plus up to 3
// (the pure slots actually replaced); real may be 0 for i>=11 (base vtable is
// 11 slots, the copy still reads 16 words).
//
// ---------------------------------------------------------------------------
// rnshim6.so: rnshim5 + vtable slot diff + installed-vptr probe.
//
// DIFF vs rnshim5.c (diagnostics only, no behaviour / construction change):
//   After the 16-slot vtable copy and the slot 7/9 overrides, every slot is
//   compared with the real vtable as resolved in RAM and only differences are
//   logged:
//     rnshim6: SLOTDIFF i=<n> ours=0x%08x real=0x%08x     (one per differing slot)
//     rnshim6: SLOTDIFF-END diffs=<count> (expect 2: slots 7 and 9)
//   Right before the vector append, once:
//     rnshim6: VPTR ours=%p real=%p stub=%p
//   Anything other than slots 7/9 in SLOTDIFF means our construction (not the
//   real module) is wrong. Log tags elsewhere still say "rnshim4:" (unchanged).
//
// ---------------------------------------------------------------------------
// rnshim5.so: rnshim4 + pc/lr -> /proc/self/maps resolution.
//
//   struct NativeModule {            // 20 bytes, FLAT (no nested Data)
//     void** vptr;                   // +0x00 -> real vtable + 8 (RAM value)
//     void*  callJS;                 // +0x04  (NULL is fine — real modules do it)
//     void** vecBegin;               // +0x08  vector<MethodContainerInterface*>
//     void** vecEnd;                 // +0x0c  {0,0,0} = consistent empty vector
//     void** vecCap;                 // +0x10
//   };
//
// DIFF vs rnshim4.c (crash diagnostics only, no behaviour change):
//   The handler now also opens/reads /proc/self/maps into a static 64 KiB
//   buffer (open/read/close, async-signal-safe) and, for pc and lr, finds the
//   containing mapping with a hand-written hex parser, then writes:
//     CRASH-MAP pc=0x........ in=<path> +0x<off>
//     CRASH-MAP lr=0x........ in=<path> +0x<off>
//   (in=(none) +0x0 when no mapping contains the address; +0x<off> relative
//   to the mapping start, i.e. the file offset to symbolise against). Nothing
//   is parsed from stdio and nothing is allocated: bounded loops over the
//   static buffer only. If both lines are absent the maps read itself failed.
//   Truncated read (buffer full) adds `CRASH-MAPS read=0x... truncated`.
//   NOTE: log tags deliberately still say "rnshim4:" (byte-identical lines).
//
// Unchanged from rnshim4.c: sigaction(SA_SIGINFO) on ABRT/SEGV/ILL/BUS at load
// + on first hook; CRASH line
//   CRASH sig=<n> pc=0x........ lr=0x........ sp=0x........
// first, then the map lines, then chain to the saved previous action (or
// raise()/_exit(1)); slot 7/9 stubs log monotonic seq=<n> before any work;
// make_stub_module address+vtable probe.
//
// Everything else = rnshim3.c verbatim: interposed
//   _ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv
// chained via dlsym(RTLD_NEXT), 8-byte non-owning shared_ptr appended, flat
// stub, lipc subscribe guards, lazy RN-ready probing w/ RETRY_CAP, and the
// no-op sdump_register_signal_handlers export (DT_NEEDED slot replacement).
//
// Build (hash-style=sysv + -z lazy REQUIRED: K7 glibc-2.20 loader rejects
// BIND_NOW / GNU_HASH .so):
//   zig cc -target arm-linux-gnueabi.2.20 -shared -fPIC -O2 -Wl,--hash-style=sysv -Wl,-z,lazy -Itools/include -o tools/rnshim7.so tools/rnshim7.c -ldl

#include <dlfcn.h>
#include <openlipc.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>

#define RETRY_CAP 20
#define LOG_PATH  "/mnt/us/kpp/rnshim.log"

static volatile unsigned g_seq;     // stub entry sequence counter (slots 7/9)

static void lg(const char *msg) {
    FILE *f = fopen(LOG_PATH, "a");
    if (f) { fputs(msg, f); fputc('\n', f); fclose(f); }
}

static void lgf(const char *fmt, ...) {
    char buf[512];
    __builtin_va_list ap; __builtin_va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    __builtin_va_end(ap);
    lg(buf);
}

// ---- async-signal-safe crash capture ---------------------------------------
// No stdio, no malloc: manual decimal/hex formatting + open/read/write/close.
// pc/lr are also resolved against /proc/self/maps (crash_emit_map below).
static const int g_crash_sigs[4] = { SIGABRT, SIGSEGV, SIGILL, SIGBUS };
static struct sigaction g_crash_old[4];
static volatile sig_atomic_t g_crash_installed;
static volatile sig_atomic_t g_crash_in_handler;

static int u2s_udec(char *p, unsigned v) {          // returns chars written
    char t[12]; int n = 0, i;
    if (!v) { p[0] = '0'; return 1; }
    while (v) { t[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    for (i = 0; i < n; i++) p[i] = t[n - 1 - i];
    return n;
}
static int u2s_hex8(char *p, unsigned v) {          // 8 lowercase hex digits
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++) p[i] = hx[(v >> (28 - 4 * i)) & 0xfu];
    return 8;
}
static int u2s_hex(char *p, unsigned v) {           // lowercase, no leading 0s
    static const char hx[] = "0123456789abcdef";
    char t[8]; int n = 0, i;
    if (!v) { p[0] = '0'; return 1; }
    while (v) { t[n++] = hx[v & 0xfu]; v >>= 4; }
    for (i = 0; i < n; i++) p[i] = t[n - 1 - i];
    return n;
}

// ---- /proc/self/maps: load + address -> mapping resolution -----------------
// Static buffer, never the stack (the faulting stack may be exhausted). 64 KiB
// of BSS (only the pages actually read get committed) covers a big Qt+RN
// process (~400-800 lines); if the file is still larger we parse the prefix
// and say so with `CRASH-MAPS ... truncated` so a missed lookup is not
// mistaken for "address in no library".
#define MAPS_MAX   65536u
#define MAPS_PNLEN 63u
static char g_maps_buf[MAPS_MAX];
static unsigned g_maps_len;
static volatile sig_atomic_t g_maps_trunc;

static void maps_load(void) {
    int fd, n;
    unsigned off = 0;
    g_maps_len = 0;
    g_maps_trunc = 0;
    fd = open("/proc/self/maps", O_RDONLY);
    if (fd < 0) return;
    while (off < MAPS_MAX) {
        n = (int)read(fd, g_maps_buf + off, MAPS_MAX - off);
        if (n <= 0) break;                          // EOF or EINTR -> stop
        off += (unsigned)n;
    }
    if (off >= MAPS_MAX) {                          // buffer full: any more?
        char probe;
        if (read(fd, &probe, 1) > 0) g_maps_trunc = 1;
    }
    close(fd);
    g_maps_len = off;
}

// Hand-written hex (no strtoul: not guaranteed malloc-free). Bounded to 16
// digits so it also copes with 64-bit-format maps (target is 32-bit: 8 digits,
// high digits would just be truncated); a longer run stops the parse, which
// merely makes that line be skipped.
static unsigned maps_hex(const char **pp) {
    const char *p = *pp;
    unsigned v = 0; int n = 0;
    for (;;) {
        char c = *p; unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
        else break;
        if (n >= 16) break;
        v = (v << 4) | d; n++; p++;
    }
    *pp = p;
    return v;
}

// Format: `<start>-<end> <perms> <offset> <dev> <inode> <path>`.
// Returns 1 and fills path (NUL-terminated, <=63 chars; "(anon)" if the
// mapping is unnamed) + *off = addr - start on a hit; 0 otherwise.
static int maps_lookup(unsigned addr, char *path, unsigned *off) {
    const char *p = g_maps_buf;
    const char *end = g_maps_buf + g_maps_len;
    path[0] = 0;
    *off = 0;
    while (p < end) {
        const char *ls = p;
        const char *q = ls;
        unsigned a, b, i, n;
        p++;                                        // always advance: no spin
        while (p < end && p[-1] != '\n') p++;       // p[-1] == '\n' here
        // Note: ls..p-1 is the line including its '\n' (or the buffer end).
        a = maps_hex(&q);
        if (q >= p - 1 || *q != '-') continue;      // malformed -> next line
        q++;
        b = maps_hex(&q);
        if (b <= a || addr < a || addr >= b) continue;
        for (i = 0; i < 4; i++) {                   // skip perms/off/dev/inode
            while (q < p && *q == ' ') q++;
            while (q < p && *q != ' ' && *q != '\n') q++;
        }
        while (q < p && *q == ' ') q++;
        n = (unsigned)((p > q) ? (p - q) : 0);
        if (n > MAPS_PNLEN) n = MAPS_PNLEN;
        if (n && q[n - 1] == '\n') n--;             // strip newline
        for (i = 0; i < n; i++) path[i] = q[i];
        path[n] = 0;
        if (!path[0]) memcpy(path, "(anon)", 7);
        *off = addr - a;
        return 1;
    }
    return 0;
}

// TWO extra lines, one write(), same rules as crash_emit (no stdio/malloc).
static void crash_emit_map(unsigned pc, unsigned lr) {
    unsigned addr[2];
    char b[256], path[64];
    unsigned off = 0, o = 0, n, i;
    int k, fd;

    addr[0] = pc; addr[1] = lr;
    maps_load();
    for (k = 0; k < 2; k++) {
        int hit = maps_lookup(addr[k], path, &off);
        memcpy(b + o, "CRASH-MAP ", 10); o += 10;
        // tag literal without a relocated pointer table: "pc" then "lr"
        b[o++] = k ? 'l' : 'p';
        b[o++] = k ? 'r' : 'c';
        memcpy(b + o, "=0x", 3); o += 3;
        o += u2s_hex8(b + o, addr[k]);
        memcpy(b + o, " in=", 4); o += 4;
        if (hit) {
            n = 0;
            while (n < MAPS_PNLEN && path[n]) { b[o++] = path[n]; n++; }
        } else {
            memcpy(b + o, "(none)", 6); o += 6;
        }
        memcpy(b + o, " +0x", 4); o += 4;
        o += u2s_hex(b + o, off);                   // off == 0 when !hit
        b[o++] = '\n';
    }
    if (g_maps_trunc) {
        memcpy(b + o, "CRASH-MAPS read=0x", 18); o += 18;
        o += u2s_hex8(b + o, g_maps_len);
        memcpy(b + o, " truncated", 10); o += 10;
        b[o++] = '\n';
    }
    fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) { write(fd, b, (unsigned)o); close(fd); }
}

static void crash_emit(int sig, unsigned pc, unsigned lr, unsigned sp) {
    char b[128];
    int o = 0, fd;
    memcpy(b + o, "CRASH sig=", 10); o += 10;
    o += u2s_udec(b + o, (unsigned)sig);
    memcpy(b + o, " pc=0x", 6); o += 6;
    o += u2s_hex8(b + o, pc);
    memcpy(b + o, " lr=0x", 6); o += 6;
    o += u2s_hex8(b + o, lr);
    memcpy(b + o, " sp=0x", 6); o += 6;
    o += u2s_hex8(b + o, sp);
    b[o++] = '\n';
    fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) { write(fd, b, (unsigned)o); close(fd); }
}

static void crash_handler(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = (ucontext_t *)ucv;
    unsigned pc = 0, lr = 0, sp = 0;
    int i = 0, idx = -1;

    (void)si;
    for (i = 0; i < 4; i++) if (g_crash_sigs[i] == sig) { idx = i; break; }
    if (g_crash_in_handler) _exit(1);               // no recursive logging
    g_crash_in_handler = 1;

#if defined(__arm__)
    if (uc) {
#if defined(__USE_MISC)
        pc = (unsigned)uc->uc_mcontext.arm_pc;
        lr = (unsigned)uc->uc_mcontext.arm_lr;
        sp = (unsigned)uc->uc_mcontext.arm_sp;
#else
        pc = (unsigned)uc->uc_mcontext.__arm_pc;
        lr = (unsigned)uc->uc_mcontext.__arm_lr;
        sp = (unsigned)uc->uc_mcontext.__arm_sp;
#endif
    }
#else
    pc = (unsigned)(unsigned long)__builtin_return_address(0);
#endif
    crash_emit(sig, pc, lr, sp);
    crash_emit_map(pc, lr);                         // 2 more lines: pc/lr -> .so+off

    // Chain to the previous disposition, then die.
    if (idx >= 0) {
        struct sigaction *old = &g_crash_old[idx];
        sigaction(sig, old, 0);                     // restore old disposition
        if (old->sa_flags & SA_SIGINFO) {
            if ((void *)old->sa_sigaction == (void *)SIG_IGN) _exit(1);
            if ((void *)old->sa_sigaction != (void *)SIG_DFL) {
                old->sa_sigaction(sig, si, ucv);
                _exit(1);
            }
        } else {
            if (old->sa_handler == SIG_IGN) _exit(1);
            if (old->sa_handler != SIG_DFL) {
                old->sa_handler(sig);
                _exit(1);
            }
        }
    }
    raise(sig);                                     // default action
    _exit(1);
}

static void install_crash_handlers(void) {
    struct sigaction sa;
    int i;
    if (g_crash_installed) return;
    g_crash_installed = 1;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    for (i = 0; i < 4; i++)
        sigaction(g_crash_sigs[i], &sa, &g_crash_old[i]);
}

__attribute__((constructor))
static void rnshim5_ctor(void) { install_crash_handlers(); }

// ---- lipc event subscription guard ----------------------------------------
// V2 subscribes to lipc events that do not exist on 5.12; liblipc returns an
// error and KindleIpc::LipcWrapper::listenToEventImpl abort()s the process.
// We interpose the subscribe APIs: log the request, and if the C API fails,
// return LIPC_OK anyway (the app will just never receive those events).
LIPCcode LipcSubscribe(LIPC *lipc, const char *service) {
    static void *real;
    if (!real) real = dlsym(RTLD_NEXT, "LipcSubscribe");
    if (getenv("RNSHIM_FAKE_SUBSCRIBE")) {
        lgf("SUBSCRIBE-GUARD: LipcSubscribe(%s) faked unconditionally", service);
        return LIPC_OK;
    }
    LIPCcode rc = ((LIPCcode (*)(LIPC*, const char*))real)(lipc, service);
    if (rc != LIPC_OK) {
        lgf("SUBSCRIBE-GUARD: LipcSubscribe(%s) rc=%d -> faked OK", service, rc);
        return LIPC_OK;
    }
    return rc;
}

LIPCcode LipcSubscribeExt(LIPC *lipc, const char *service, const char *name,
                          LipcEventCallback callback, void *data) {
    static void *real;
    if (!real) real = dlsym(RTLD_NEXT, "LipcSubscribeExt");
    if (getenv("RNSHIM_FAKE_SUBSCRIBE")) {
        lgf("SUBSCRIBE-GUARD: Ext(%s/%s) faked unconditionally",
            service, name?name:"(all)");
        return LIPC_OK;
    }
    LIPCcode rc;
    if (name)
        rc = ((LIPCcode (*)(LIPC*, const char*, const char*, LipcEventCallback, void*))
              real)(lipc, service, name, callback, data);
    else
        rc = ((LIPCcode (*)(LIPC*, const char*))real)(lipc, service);
    if (rc != LIPC_OK) {
        lgf("SUBSCRIBE-GUARD: Ext(%s/%s) rc=%d -> faked OK",
            service, name?name:"(all)", rc);
        return LIPC_OK;
    }
    return rc;
}

LIPCcode LipcSubscribeExtMulti(LIPC *lipc, const char *service, const char *name,
                               LipcEventCallback callback, void *data) {
    static void *real;
    if (!real) real = dlsym(RTLD_NEXT, "LipcSubscribeExtMulti");
    LIPCcode rc = ((LIPCcode (*)(LIPC*, const char*, const char*, LipcEventCallback, void*))
                   real)(lipc, service, name, callback, data);
    if (rc != LIPC_OK) {
        lgf("SUBSCRIBE-GUARD: Multi(%s/%s) rc=%d -> faked OK", service, name?name:"(all)", rc);
        return LIPC_OK;
    }
    return rc;
}

// slot 3/4/5 replacement (base-class pure virtual): return immediately.
// Signatures unknown (some return a struct via sret) — a no-op that returns
// is still strictly better than __cxa_pure_virtual's abort(). Stored as a
// plain ARM address (no thumb bit), like every other slot we install.
__attribute__((noinline, used))
static void noop(void) { }

// slot 7 replacement: triggerAggregateConstants(sret, ConstantAggregator&)
// The real impl merge-walks the aggregator (needs module storage we don't
// fake).  We just build a valid empty JsonContainer into sret.
static void *stub_aggconst_sret(void *sret, void *self, void *agg) {
    unsigned seq = __atomic_add_fetch(&g_seq, 1u, __ATOMIC_RELAXED);
    static void *(*createJsonObject)(void *);
    lgf("rnshim4: ENTER slot7 triggerAggregateConstants seq=%u self=%p agg=%p sret=%p",
        seq, self, agg, sret);                       // log BEFORE any work
    if (!createJsonObject)
        createJsonObject = (void *(*)(void *))dlsym(RTLD_DEFAULT,
            "_ZN5utils4json13JsonContainer16createJsonObjectEv");
    if (createJsonObject) createJsonObject(sret);
    lg("rnshim4: aggconst stubbed (empty json)");
    return sret;
}
// slot 9 replacement: invoke(this(sret rc), methodId, JsonContainer args, cbid)
// Log everything; return a default (empty) JsonContainer exactly like the real
// unknown-method path (0x76a38: JsonContainer ctor into sret).
static void *rnshim_stub_invoke(void *sret, void *self, unsigned mid,
                                void *args, long long cbid) {
    unsigned seq = __atomic_add_fetch(&g_seq, 1u, __ATOMIC_RELAXED);
    lgf("rnshim4: ENTER slot9 invoke seq=%u moduleId=%u callbackId=%lld self=%p args=%p",
        seq, mid, cbid, self, args);                 // log BEFORE any work
    if (args) {
        const char *s = (const char *)args;
        char buf[128];
        unsigned cl = 0;
        while (cl < 100 && s[cl]) { buf[cl] = s[cl]; cl++; }
        buf[cl] = 0;
        lgf("rnshim4: invoke seq=%u args=%s", seq, buf);
    }
    static void *(*jc_ctor)(void *);
    if (!jc_ctor)
        jc_ctor = (void *(*)(void *))dlsym(RTLD_DEFAULT,
            "_ZN5utils4json13JsonContainerC1Ev");
    if (jc_ctor) jc_ctor(sret);
    else memset(sret, 0, 12);
    return sret;
}

static void **g_real_vptr;          // real vtable ptr (captured from a real module)
static void *g_real_module;         // first real module object (probe reference)
static void **g_base_vptr;          // base NativeModule vtable+8 (from dlsym)
static unsigned g_base_tried;       // 1 once the base symbol lookup was attempted
static unsigned g_setup_done;       // 1 once setup_stub() ran
static unsigned g_have_real_vptr;   // 1 once captured
static int g_emit_started;          // 1 once emit thread launched
static int g_inject_mode = -1;      // -1 unknown, 0 off (default), 1 on (RNSHIM_INJECT=1)
static unsigned g_invocations;      // total hook invocations
static unsigned g_retries;          // RN-not-ready attempts so far
static unsigned g_disabled;         // 1 = permanent passthrough
static unsigned g_injected_once;    // 0/1, for the single INJECTED line

// ---------------------------------------------------------------------------
// One-time setup (lazy).  Returns 1 on success, 0 on failure (caller logs
// the retry / degrades to passthrough).
// ---------------------------------------------------------------------------
static int setup_stub(void) {
    void *h = dlopen("libReactNative.so", RTLD_NOLOAD | RTLD_NOW);
    if (!h) return 0;                                   // caller logs retry

    void *vtv = dlsym(h, "_ZTVN11reactNative12nativeModule12NativeModuleE");
    if (!vtv) { lg("rnshim4: no vtable sym"); return 0; }

    // rnshim7: prefer the BASE NativeModule vtable as the copy source.  The
    // ctor installs GOT(sym)+8 (offset-to-top + RTTI = 8 bytes, ARM32), so
    // sym+8 has exactly the shape of an installed vptr (slot0 first).
    if (!g_base_tried) {
        g_base_tried = 1;
        void *bsym = dlsym(RTLD_DEFAULT,
                           "_ZTVN11reactNative12nativeModule12NativeModuleE");
        const char *via = "RTLD_DEFAULT";
        if (!bsym) { bsym = vtv; via = "libReactNative handle"; }
        if (bsym) {
            g_base_vptr = (void **)((char *)bsym + 8);
            lgf("rnshim7: base vtable sym=%p (via %s) -> g_base_vptr=%p",
                bsym, via, (void *)g_base_vptr);
        } else {
            lg("rnshim7: base vtable sym NOT found, will use real module vptr");
        }
    }

    // VERIFIED vptr value comes from the FIRST REAL MODULE at runtime (the
    // ctor computes it via GOT: vptr = mem32[0x303720]+8, NOT the symbol+12).
    // Log it; if we have it, reuse for the stub. Fallback: symbol+12.
    g_real_vptr = (void **)((char *)vtv + 12);
    lgf("rnshim4: real vptr(sym+12)=%p (will prefer real-module value)",
        (void *)g_real_vptr);
    g_setup_done = 1;
    return 1;
}

// ---------------------------------------------------------------------------
// Build stub module: flat object + OWN vtable copy built from the BASE
// NativeModule vtable when available, else the first real module's vtable.
// Override:
//   slots 3/4/5: pure virtual on the base -> local noop (no abort).
//   slot 7 triggerAggregateConstants: real impl walks agg internals our stub
//          can't satisfy -> replace with createJsonObject(sret) + return.
//   slot 9 invoke: ours (GetCards later); real one would deref method vector.
// All other slots keep their source implementations (safe on the zeroed
// object: base-class slots only touch NativeModule fields we model).
static void *make_stub_module(void) {
    void *m = calloc(1, 32);
    if (!m) return 0;
    void **vtp = (void **)calloc(1, 16 * sizeof(void *));
    if (!vtp) { free(m); return 0; }

    // rnshim7: source = base NativeModule vtable when resolved, else the first
    // real module (rnshim6 behaviour). Both are installed-vptr shaped, so
    // src[0] is virtual slot 0.
    void **src = g_base_vptr ? g_base_vptr : g_real_vptr;
    if (!src) { lg("rnshim7: no vtable source at all, abort stub"); free(vtp); free(m); return 0; }
    lgf("rnshim7: VTABLESRC %s base=%p real=%p src=%p",
        g_base_vptr ? "base" : "real-module",
        (void *)g_base_vptr, (void *)g_real_vptr, (void *)src);
    for (int i = 0; i < 16; i++) vtp[i] = src[i];
    // slot n of the installed vtable is vtp[n] (src already points at slot 0)
    vtp[7] = (void *)stub_aggconst_sret;
    vtp[9] = (void *)rnshim_stub_invoke;
    /* always neutralise base-class pure/overridable slots 3,4,5 */
    vtp[3] = (void *)noop;
    vtp[4] = (void *)noop;
    vtp[5] = (void *)noop;
    lg("rnshim7: forced noop on slots 3,4,5");

    // ---- rnshim7: neutralise the base-class pure virtuals (slots 3/4/5) ----
    // Calling one of those otherwise lands in __cxa_pure_virtual -> abort().
    // The address can be libc++abi's symbol or a local PLT stub in
    // libReactNative, so accept either of two candidates: the dlsym'd
    // __cxa_pure_virtual, and the common value of the base's 3/4/5 triple.
    {
        void *cand[2]; int nc = 0;
        const char *cname[2];
        void *pv = dlsym(RTLD_DEFAULT, "__cxa_pure_virtual");
        if (pv) { cand[nc] = pv; cname[nc] = "cxa"; nc++; }
        if (g_base_vptr) {
            void *b3 = g_base_vptr[3], *b4 = g_base_vptr[4], *b5 = g_base_vptr[5];
            if (b3 && b3 == b4 && b4 == b5) {
                unsigned mask = (unsigned)b3 & ~1u;
                int seen = 0;
                for (int k = 0; k < nc; k++)
                    if (((unsigned)cand[k] & ~1u) == mask) seen = 1;
                if (!seen) { cand[nc] = b3; cname[nc] = "base3/4/5"; nc++; }
            }
        }
        unsigned o3 = (unsigned)vtp[3], o4 = (unsigned)vtp[4], o5 = (unsigned)vtp[5];
        for (int s = 3; s <= 5; s++) {
            unsigned v = (unsigned)vtp[s];
            if (!v) continue;
            for (int k = 0; k < nc; k++) {
                if ((v & ~1u) == ((unsigned)cand[k] & ~1u)) {
                    lgf("rnshim7: PURE->noop at slot %d (was 0x%08x matched=%s)",
                        s, v, cname[k]);
                    vtp[s] = (void *)noop;
                    break;
                }
            }
        }
        lgf("rnshim7: pure-note orig3..5=0x%08x 0x%08x 0x%08x cand0=%p nc=%d",
            o3, o4, o5, nc ? cand[0] : (void *)0, nc);
    }

    // ---- diagnostics: compare ALL 16 copied slots with the SAME source -----
    // Only slots 7/9 (and any pure slot we replaced) are ours; any other
    // mismatch means our construction (or the chosen source) is wrong.
    {
        void **real_vt = src;
        unsigned diffs = 0;
        for (int i = 0; i < 16; i++) {
            if (vtp[i] != real_vt[i]) {
                diffs++;
                lgf("rnshim6: SLOTDIFF i=%d ours=0x%08x real=0x%08x",
                    i, (unsigned)vtp[i], (unsigned)real_vt[i]);
            }
        }
        lgf("rnshim6: SLOTDIFF-END diffs=%u (expect 2: slots 7 and 9, + up to 3 pure)", diffs);
    }
    ((void **)m)[0] = vtp;   // installed vptr == slot0 (src/src+... shape)
    // replicate ctor: JsonContainer at +0x14
    static void *(*createJsonObject)(void *);
    if (!createJsonObject)
        createJsonObject = (void *(*)(void *))dlsym(RTLD_DEFAULT,
            "_ZN5utils4json13JsonContainer16createJsonObjectEv");
    if (createJsonObject) createJsonObject((char *)m + 20);

    // ---- diagnostics (item 2 + 3): addresses and coarse vtable probe -------
    lgf("rnshim4: make_stub_module stub=%p vptr=%p vtp=%p realmod=%p",
        m, (void *)vtp, (void *)vtp, g_real_module);
    {
        char b[300]; int o = 0;
        void **rm = (void **)g_real_module;
        o += snprintf(b + o, sizeof(b) - o,
                      "rnshim4: probe copy[0..3]=%p %p %p %p",
                      vtp[0], vtp[1], vtp[2], vtp[3]);
        o += snprintf(b + o, sizeof(b) - o,
                      " | vslot0..3=%p %p %p %p",
                      vtp[2], vtp[3], vtp[4], vtp[5]);
        if (rm)
            o += snprintf(b + o, sizeof(b) - o,
                          " | real[0..3]=%p %p %p %p",
                          rm[0], rm[1], rm[2], rm[3]);
        else
            o += snprintf(b + o, sizeof(b) - o, " | real[0..3]=(not captured)");
        lg(b);
    }
    return m;
}

// ---------------------------------------------------------------------------
// TODO(later): register a MethodContainerInterface* (e.g. GetCards/promise)
// into the stub's +8/+0xc/+0x10 vector — or better, into a per-instance
// container passed to getMethodDescriptors.  Per the verified layout report,
// an EMPTY method vector is the correct, safe state for step 1; do NOT invent
// container objects until JS stops crashing on null modules and we can build
// a real MethodContainerInterface-compatible object.
// ---------------------------------------------------------------------------
__attribute__((unused))
static void rnshim2_add_method_container(void *module, void *container) {
    /* TODO: push container into ((void***)module)[2..4] vector (grow via realloc).
       Not implemented for S1.2-r2 — empty vector is correct per spec. */
    (void)module; (void)container;
}

// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// L3: emit HomeLoad via an EXISTING module (no new C++ object).
//   NativeModuleInterface::sendJSEvent(const std::string&, JsonContainer&&)
//   internally does callJSModule("RCTDeviceEventEmitter","emit",[name,args]).
//   Requires only any real module as `this` (used for one vptr[0] call) and a
//   non-NULL [this+4] callJS interface (installed by the framework post-init).
// ---------------------------------------------------------------------------
static void emit_json(const char *evname, const char *json) {
    void *m = g_real_module;
    if (!m) { lg("rnshim8: emit: no real module yet"); return; }
    if (!*(void **)((char *)m + 4)) { lg("rnshim8: emit: callJS iface NULL, skip"); return; }

    typedef void (*send_t)(void *, const void *, void *);
    typedef void (*ss_ctor_t)(void *, const char *, const void *);
    typedef void (*jc_ctor_t)(void *, const void *);
    typedef void (*dtor_t)(void *);

    send_t    send = (send_t)    dlsym(RTLD_DEFAULT,
        "_ZN11reactNative12nativeModule21NativeModuleInterface11sendJSEventERKSsON5utils4json13JsonContainerE");
    ss_ctor_t ssC  = (ss_ctor_t) dlsym(RTLD_DEFAULT, "_ZNSsC1EPKcRKSaIcE");
    jc_ctor_t jcC  = (jc_ctor_t) dlsym(RTLD_DEFAULT, "_ZN5utils4json13JsonContainerC1ERKSs");
    dtor_t    jcD  = (dtor_t)    dlsym(RTLD_DEFAULT, "_ZN5utils4json13JsonContainerD1Ev");
    dtor_t    ssD  = (dtor_t)    dlsym(RTLD_DEFAULT, "_ZNSsD1Ev");

    if (!send || !ssC || !jcC) { lg("rnshim8: emit: missing symbol, abort emit"); return; }

    char nm[64] __attribute__((aligned(8)));
    char js[16384] __attribute__((aligned(8)));   /* cards payload can be KBs */
    char jc[16] __attribute__((aligned(8)));
    int  dummy = 0;
    memset(nm, 0, sizeof nm); memset(js, 0, sizeof js); memset(jc, 0, sizeof jc);

    if (strlen(json) >= sizeof js - 1) {
        lgf("rnshim8: emit %s: payload too big (%u), skipped", evname, (unsigned)strlen(json));
        return;
    }
    ssC(nm, evname, &dummy);
    ssC(js, json, &dummy);
    jcC(jc, js);
    lgf("rnshim8: emit %s -> sendJSEvent", evname);
    send(m, nm, jc);
    lgf("rnshim8: emit %s returned ok", evname);
    if (jcD) jcD(jc);
    if (ssD) { ssD(js); ssD(nm); }
}

/* ---- L10: real library cards from /var/local/cc.db ---- */
static void jesc(char *dst, size_t cap, const char *src) {
    size_t o = 0;
    for (; src && *src && o + 8 < cap; src++) {
        unsigned char c = (unsigned char)*src;
        if (c < 0x80) {
            if (c == '"' || c == '\\') { dst[o++] = '\\'; dst[o++] = (char)c; }
            else if (c == '\n') { dst[o++] = '\\'; dst[o++] = 'n'; }
            else if (c == '\t') { dst[o++] = ' '; }
            else if (c >= 0x20) { dst[o++] = (char)c; }
            continue;
        }
        /* validate a UTF-8 sequence; drop it if malformed (e.g. cut by fgets) */
        int len = (c >= 0xF0 && c <= 0xF4) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC2 && c <= 0xDF) ? 2 : 0;
        int ok = len > 0;
        for (int k = 1; ok && k < len; k++) {
            unsigned char cc = (unsigned char)src[k];
            if (!cc || (cc & 0xC0) != 0x80) ok = 0;
        }
        if (!ok) continue;
        for (int k = 0; k < len; k++) dst[o++] = *src++;
        src--;                          /* loop's src++ re-advances */
    }
    dst[o] = 0;
}

/* pull the first "display":"..." value out of a j_titles / j_credits blob */
static void first_display(const char *json, char *out, size_t cap) {
    const char *k = json ? strstr(json, "\"display\":\"") : NULL;
    size_t o = 0;
    out[0] = 0;
    if (!k) return;
    k += 11;
    while (*k && *k != '"' && o + 1 < cap) {
        if (*k == '\\' && k[1]) k++;          /* keep escaped char as-is */
        out[o++] = *k++;
    }
    out[o] = 0;
}

static char g_cards_json[8192];

static int build_cards(void) {
    FILE *pf = popen(
        "LD_PRELOAD= sqlite3 -separator '~|~' /var/local/cc.db "
        "\"select p_uuid, j_titles, j_credits, ifnull(p_thumbnail,'') from Entries "
        "where p_type='Entry:Item' and p_mimeType like '%ebook%' "
        "order by p_lastAccess desc limit 12;\" 2>/dev/null", "r");
    if (!pf) { lg("rnshim8: cards: popen failed"); return 0; }

    size_t o = 0;
    int n = 0;
    char line[8192];
    /* ONE card holding all books ("From Your Library"), like stock home. */
    size_t io = 0;
    char items[6144];
    items[0] = 0;

    while (fgets(line, sizeof(line), pf) && io + 700 < sizeof(items)) {
        size_t ln = strlen(line);
        while (ln && (line[ln-1] == '\n' || line[ln-1] == '\r')) line[--ln] = 0;
        char *uuid = line;
        char *t1 = strstr(line, "~|~"); if (!t1) continue; *t1 = 0; t1 += 3;
        char *t2 = strstr(t1, "~|~"); if (!t2) continue; *t2 = 0; t2 += 3;
        char *thumb = t2;
        char *t3 = strstr(t2, "~|~"); if (t3) { *t3 = 0; thumb = t3 + 3; }

        char title[256], author[160], jt[256], ja[160], jth[512];
        first_display(t1, title, sizeof title);
        first_display(t2, author, sizeof author);
        if (!title[0]) continue;
        jesc(jt, sizeof jt, title);
        jesc(ja, sizeof ja, author[0] ? author : "Unknown");
        if (thumb[0]) {
            jesc(jth, sizeof jth, thumb);
        } else {
            /* generated cover (gen_covers.py), falls back to a KPP svg */
            snprintf(jth, sizeof jth, "/mnt/us/kpp/covers/%s.png", uuid);
            if (access(jth, R_OK) != 0)
                snprintf(jth, sizeof jth, "/app/KPPMainApp/res/KPPUIChrome/Store.svg");
        }

        io += (size_t)snprintf(items + io, sizeof(items) - io,
            "%s{\"asin\":\"%s\",\"asinType\":\"EBOK\",\"asinBadgeType\":\"\","
            "\"imagePath\":\"%s\",\"booktitle\":\"%s\",\"author\":\"%s\"}",
            n ? "," : "", uuid, jth, jt, ja);
        n++;
    }
    if (!n) { pclose(pf); lg("rnshim8: cards: no titles parsed"); return 0; }

    o += (size_t)snprintf(g_cards_json + o, sizeof(g_cards_json) - o,
        "{\"cards\":[{\"CardId\":\"from-your-library\",\"Template\":\"Template18Card\","
        "\"CardData\":{\"title\":\"From Your Library\",\"templateId\":\"Template18\","
        "\"titleActionsUrl\":\"\",\"campaignId\":\"ccdb\",\"itemsCount\":%d,"
        "\"cardData\":[%s]}}]}", n, items);   /* ]cardData }CardData }Card ]cards }root */
    pclose(pf);
    lgf("rnshim8: cards: built 1 card with %d items (%u bytes)", n, (unsigned)o);
    return n;
}
#if 0
static void unused_tail(void) {
}
#endif

static void emit_homeload(void) {
    if (!build_cards()) {
        lg("rnshim8: cards: no books found, skipping HomeLoad");
        return;
    }
    emit_json("HomeLoad", g_cards_json);
}

/* ---- L14: clear JS context-menu lock after returning from another app ----
 * KPP JS sets forcePreventContextMenuLaunchDuringAppStateChange=true when a
 * configured app goes foreground (suspendJSButtonCallback), and only
 * updateStateForChromeConfigChange() clears it (needs contextMenuList key).
 * We watch appmgrd activeApp and emit that event on the transition back. */
static void *menuunlock_thread(void *arg) {
    (void)arg;
    static int last_other;   /* 1 while a non-KPP app is foreground */
    sleep(6);
    for (;;) {
        char app[96] = "";
        FILE *pf = popen("LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null", "r");
        if (pf && fgets(app, sizeof app, pf)) {
            size_t n = strlen(app);
            while (n && (app[n-1]=='\\n'||app[n-1]=='\\r'||app[n-1]==' ')) app[--n]=0;
        }
        if (pf) pclose(pf);

        int is_kpp = (strstr(app, "KPPMainApp") || strstr(app, "booklet.home") || !app[0]);
        if (!is_kpp) {
            last_other = 1;
        } else {
            /* keep clearing: native may set the lock again right after our emit
             * (appStateChangePendingJS arrives late), so re-send periodically. */
            static int ticks;
            if (last_other || (ticks++ % 3) == 0) {
                if (last_other) {
                    last_other = 0;
                    lg("rnshim8: menuunlock: back to KPP -> clearing menu lock");
                }
                emit_json("KPPChrome_configChanged",
                    "{\"contextMenuList\":["
                    "{\"id\":\"chrome.header.overflow.menu.goodreads\"},"
                    "{\"id\":\"chrome.header.overflow.menu.browser\"},"
                    "{\"id\":\"chrome.header.overflow.menu.settings\"},"
                    "{\"id\":\"chrome.header.overflow.menu.legal\"},"
                    "{\"id\":\"chrome.header.overflow.menu.kindle_special_offers\"}]}");
            }
        }
        sleep(2);
    }
    return NULL;
}

/* ---- L8: drive the JS toolbar per foreground app (ChromeAndKPPAppConfig).
 * JS ChromeHeader is data-driven by navBarConfig; emit the app variant when a
 * legacy app (settings/browser/...) is foreground, and the home variant when
 * KPP returns.  Poll appmgrd activeApp every 2 s (root lipc-get-prop). ---- */
static char g_cur_app[96];      /* currently rendered app ("" = home default) */

static void emit_toolbar(const char *title, int is_home) {
    char json[900];
    if (is_home) {
        /* restore the default home search bar config */
        snprintf(json, sizeof(json),
            "{\"chromeConfig\":{\"navBarConfig\":{\"template\":\"search\",\"title\":\"\",\"secondaryTitle\":\"\",\"buttonsConfig\":[],\"secondaryButtonsConfig\":[],\"inBookButtonsConfig\":[]}}}");
    } else {
        snprintf(json, sizeof(json),
            "{\"chromeConfig\":{\"navBarConfig\":{\"template\":\"title\",\"title\":\"%s\",\"secondaryTitle\":\"\",\"buttonsConfig\":[],\"secondaryButtonsConfig\":[],\"inBookButtonsConfig\":[]}}}",
            title);
    }
    emit_json("ChromeAndKPPAppConfig", json);
}

static void *appbar_thread(void *arg) {
    (void)arg;
    sleep(4);                       /* let bridge + home settle */
    for (;;) {
        char app[96] = "";
        FILE *pf = popen("LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null", "r");
        if (pf && fgets(app, sizeof(app), pf)) {
            size_t n = strlen(app);
            while (n && (app[n-1]=='\n' || app[n-1]=='\r' || app[n-1]==' ')) app[--n]=0;
            if (!n) strcpy(app, "none");
        }
        if (pf) pclose(pf);

        const char *cur = g_cur_app[0] ? g_cur_app : "KPP";
        if (strcmp(app, cur) == 0) { sleep(2); continue; }

        if (strstr(app, "KPPMainApp") || strstr(app, "booklet.home")) {
            lgf("rnshim8: appbar: foreground=%s -> home toolbar", app);
            emit_toolbar("", 1);
            strcpy(g_cur_app, "");
        } else if (strstr(app, "booklet.settings")) {
            lgf("rnshim8: appbar: foreground=%s -> settings toolbar", app);
            emit_toolbar("Settings", 0);
            strcpy(g_cur_app, app);
        } else if (strstr(app, "browser")) {
            lgf("rnshim8: appbar: foreground=%s -> browser toolbar", app);
            emit_toolbar("Browser", 0);
            strcpy(g_cur_app, app);
        } else {
            /* other legacy apps: no toolbar change, just record */
            strcpy(g_cur_app, app);
        }
        sleep(2);
    }
    return NULL;
}

static void *emit_thread(void *arg) {
    (void)arg;
    /* HomeStore registers its HomeLoad listener some time after bridge start,
       so retry across a wide window (covers ~2..30 s). */
    for (int i = 0; i < 12; i++) {
        sleep(2);
        emit_homeload();
    }
    return NULL;
}

// Hook
// ---------------------------------------------------------------------------
typedef void *(*getmods_t)(void *sret, void *self);

// libstackdump.so.1 was replaced by this shim in DT_NEEDED, so we must
// provide the one symbol KPPMainAppV1 imports from it (debug helper — no-op).
__attribute__((visibility("default")))
void sdump_register_signal_handlers(void) { }

__attribute__((visibility("default")))
void *_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv(
        void *ret_sret, void *self) {
    static getmods_t real;
    install_crash_handlers();     // idempotent; belt-and-braces vs ctor
    g_invocations++;

    if (!real) {
        real = (getmods_t)dlsym(RTLD_NEXT,
            "_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv");
        if (!real) lg("rnshim4: real impl NOT found via RTLD_NEXT (once)");
    }
    lgf("rnshim4: call #%u real=%p", g_invocations, (void *)real);

    if (!real) {
        void **vec = (void **)ret_sret;
        vec[0] = vec[1] = vec[2] = 0;
        return ret_sret;
    }

    void *rv = real(ret_sret, self);
    void **vec = (void **)ret_sret;
    unsigned n = (vec[0] && vec[1] && vec[1] >= vec[0])
               ? (unsigned)(((unsigned long)vec[1] - (unsigned long)vec[0]) / 8u)
               : 0;
    lgf("rnshim4: real module count=%u", n);

    if (g_disabled) return rv;

    // Lazy setup: probe whether RN is already loaded.  If not, return the
    // real vector UNCHANGED and count the retry.  (setup_stub only verifies
    // RN presence; the real vptr is captured from a real module below.)
    if (!g_have_real_vptr) {
        void *h = dlopen("libReactNative.so", RTLD_NOLOAD | RTLD_NOW);
        if (!h) {
            g_retries++;
            lgf("rnshim4: RN not ready, retry %u", g_retries);
            if (g_retries >= RETRY_CAP) {
                g_disabled = 1;
                lg("rnshim4: retry cap reached — injection permanently disabled, pure passthrough");
            }
            return rv;
        }
    }

    // rnshim7: resolve the base NativeModule vtable (libReactNative is loaded
    // at this point — the probe above returned early otherwise).
    if (!g_setup_done) setup_stub();

    // Capture the REAL module's vptr from the first real module (flat 20-byte
    // object: [0]=vptr, [1]=callJS, [2..4]=method vector). This is the true
    // runtime value the ctor computed via GOT (symbol+12 was wrong).
    if (!g_have_real_vptr && n > 0) {
        void **sp0 = (void **)vec[0];
        void *nmod = sp0[0];
        if (nmod) {
            void **nm = (void **)nmod;
            g_real_vptr = nm[0];
            g_real_module = nmod;
            g_have_real_vptr = 1;
            lgf("rnshim4: REAL module vptr=%p callJS=%p vec={%p,%p,%p}",
                nm[0], nm[1], nm[2], nm[3], nm[4]);
            {   // dump the real vtable as seen in RAM (first 14 slots)
                char b[320]; int o = 0;
                void **rvp = (void **)nm[0];
                o += snprintf(b+o, sizeof(b)-o, "rnshim4: real vtable slots:");
                for (int i = 0; i < 14 && o < (int)sizeof(b)-16; i++)
                    o += snprintf(b+o, sizeof(b)-o, " [%d]=%p", i, rvp[i]);
                lg(b);
            }
        }
    }

    // L3: launch the one-shot HomeLoad emit thread (independent of injection).
    if (!g_emit_started && g_real_module) {
        pthread_t t;
        g_emit_started = 1;
        if (pthread_create(&t, NULL, emit_thread, NULL) == 0) {
            pthread_detach(t);
            lg("rnshim8: emit thread started");
        } else {
            lg("rnshim8: emit thread FAILED");
        }
        /* menuunlock thread DISABLED: fabricated contextMenuList replaced the
         * real chrome config (toolbar vanished). The JS lock can only be
         * cleared safely with the genuine config from native. See STATE.md 2.37. */
        (void)menuunlock_thread;
        /* appbar thread DISABLED: hard-coded per-app toolbars were a dead end.
         * The real 5.13.7 flow is per-app configureChrome JSON sent by each app
         * itself (buttons with real handlers). See STATE.md 2.31/2.32. */
        if (0) {
            pthread_t t2;
            pthread_create(&t2, NULL, appbar_thread, NULL);
        }
    }

    // Injection is opt-in (RNSHIM_INJECT=1). Default OFF: injection is known to
    // abort, and the L3 emit test must run in a clean process.
    if (g_inject_mode < 0) {
        const char *e = getenv("RNSHIM_INJECT");
        g_inject_mode = (e && e[0] == '1') ? 1 : 0;
        lgf("rnshim8: inject_mode=%d (set RNSHIM_INJECT=1 to enable)", g_inject_mode);
    }
    if (!g_inject_mode) return rv;

    // Inject: append one 8-byte shared_ptr {stub_obj, NULL ctrl}.
    void *stub = make_stub_module();
    if (!stub) { lg("rnshim4: stub calloc failed, skip inject"); return rv; }
    lgf("rnshim4: appending stub=%p vptr=%p", stub, g_real_vptr);

    if (vec[1] == vec[2]) {               // need capacity
        unsigned newcap = n ? n * 2 : 4;
        void *nb = realloc(vec[0], newcap * 8);
        if (!nb) { lg("rnshim4: realloc FAILED, skip inject"); return rv; }
        vec[0] = nb;
        vec[1] = (char *)nb + n * 8;
        vec[2] = (char *)nb + newcap * 8;
        lg("rnshim4: vector grown");
    }
    if (!g_injected_once) {               // log the installed vptr once
        void **srm = (void **)g_real_module;
        void **sreal = (srm && srm[0]) ? (void **)srm[0] : g_real_vptr;
        lgf("rnshim6: VPTR ours=%p real=%p stub=%p",
            ((void **)stub)[0], (void *)sreal, stub);
    }
    ((void **)vec[1])[0] = stub;          // shared_ptr obj  = our 20-byte stub
    ((void **)vec[1])[1] = 0;             // shared_ptr ctrl = NULL (non-owning)
    vec[1] = (char *)vec[1] + 8;
    lgf("rnshim4: flat stub appended, count now %u",
        (unsigned)(((unsigned long)vec[1] - (unsigned long)vec[0]) / 8u));

    if (!g_injected_once) {
        g_injected_once = 1;
        lg("rnshim4: INJECTED");
    }
    return rv;
}
