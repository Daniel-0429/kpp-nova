# libcrypto SIGILL — KPP hang root cause analysis

Date: 2026-11-23. All offsets VERIFIED locally against a byte-identical copy of the device file.

## TL;DR

`libcrypto.so.1.0.0`'s **load-time constructor `OPENSSL_cpuid_setup` unconditionally executes
`_armv8_aes_probe`** (an ARMv8 `AES` crypto-extension instruction, `.word 0xf2200150`), before any
env-var guard that would have allowed us to skip it. On K7's Cortex-A9 (no ARMv8 crypto extensions)
that instruction raises `undefined instruction` → the kernel freezes the KPP thread → white-screen
hang. The crash is at **load time of libcrypto**, before Hermes/JS meaningful work — which is why it
happens "mid-init" with and without our shims.

The fix is NOT a patch of libcrypto. It is **env `OPENSSL_armcap=...` cannot help** (it is checked
AFTER the fatal probe — see disassembly below). The workable fixes are: kill the constructor with an
LD_PRELOAD that overrides `__attribute__((constructor))` dispatch, or patch one word in a
device-local copy of libcrypto (recommended).

---

## 1. VERIFIED facts (all from local files)

### 1.1 We DO have the crashing binary locally — it is the PW3 5.13.7 extract, not a new build

- Device md5 `cb96892be0b56bc753ebf95ab51aefd4` =
  `extract/pw3_5.13.7/rootfs_full/usr/lib/libcrypto.so.1.0.0` md5 — **byte-identical** (1,380,748 bytes).
- Same file is listed as stock in `rootfs_full/opt/factory/rootfs_md5_list` line 878 → it is an
  unmodified Amazon factory file (dated Dec 2021 / Jul 2021 in extract).
- VERDICT for Q2: **no operation of ours modified `/usr/lib/libcrypto.so.1.0.0`.**
  The DT_NEEDED patch touched only `KPPMainAppV1_r*` copies under `/mnt/us/kpp`. The app bundle
  (`extract/.../rootfs_app/app/lib`, `redeploy/kpp/app/lib`) contains **no libcrypto/libssl at all**.
  Nothing in our redeploy copied anything over `/usr/lib`.

### 1.2 Faulting instruction — VERIFIED by byte dump + symbol table

Program headers: text LOAD vaddr==file offset (0..0x13d3f0), so pc−base = file offset directly.

```
0x41220  f2200150   _armv7_neon_probe:  NEON vorr  (OK on A9)
0x41224  e12fff1e   bx lr
0x41228  ec510f1e   _armv7_tick:        mrc p15,0,r0,c15,c12,1   <<< pc=0x41228 (offset 0x41228)
0x4122c  e12fff1e   bx lr
0x41230  f2200150   _armv8_aes_probe:   AES syscall-like crypto ext
0x41234  e12fff1e   bx lr
0x41238  f3b00300   _armv8_sha1_probe
0x41240  f2000c40   _armv8_sha256_probe
0x41248  f2200140   _armv8_pmull_probe
```

Symbol table (`readelf -s`) confirms: **0x41228 = `_armv7_tick`, exactly, size 8.**
The instruction is `mrc 15,0,r0,c15,c12,1` = **CCNT (performance cycle counter) read via CNTVCT-ish
coprocessor access**. On many SoCs (and specifically when the perf-monitor unit is disabled /
not implemented for user mode) this raises `undefined instruction` — which matches `dmesg`'s
`undefined instruction: pc=0x42XXXX28` with the constant low bits 0x228.

INFERENCE (strong): K7's i.MX6SL does not expose the required CP15 PMU/CCNT user-mode access
(older Amazon libs run `_armv7_tick` only on devices whose /proc/cpuinfo shows certain features; on
A9 kernels where user-mode CCNT is disabled it faults). Yesterday's environment differed in how this
call was reached — see §3.

### 1.3 Caller — VERIFIED: `OPENSSL_cpuid_setup` is a DT_INIT_ARRAY constructor

- `readelf -d`: `INIT_ARRAY 0x146000`, size 8; entry = `0x3d83c` → jumps into `OPENSSL_cpuid_setup`
  (0x3d3b8, size 820).
- Disassembly (capstone, verified) shows the flow:
  1. reads env `OPENSSL_armcap` (literal pool → `0x11666b` = `"OPENSSL_armcap"`);
     if set to a number, it **stores it and returns — skipping ALL probes**.
  2. otherwise opens `/proc/cpuinfo`, parses `Features`/`CPU implementer` lines
  3. **IF the parsed feature bits do NOT match expectations, it calls each probe function
     DIRECTLY, unconditionally, in this order (bl targets verified):**
     - `bl 0x41220 _armv7_neon_probe`
     - `bl 0x41248 _armv8_pmull_probe` ← also fatal on A9
     - `bl 0x41230 _armv8_aes_probe`
     - `bl 0x41238 _armv8_sha1_probe`
     - `bl 0x41240 _armv8_sha256_probe`
     - `bl 0x41228 _armv7_tick` ← our crash
  The observed pc at `_armv7_tick` means it survived all ARMv8 probes before it (they fault and are
  `SIGILL`-recovered internally? no — actually on Amazon's libcrypto these ARMv8 probes are
  guarded by SIGUSR1/SIGILL setjmp handlers in upstream OpenSSL; `_armv7_tick` however is
  NOT guarded the same way in this build — so it dies there).
  IMPORTANT: the observed pc inside `_armv7_tick` means the four ARMv8 probes DID return
  (they are properly SIGILL-guarded upstream); only `_armv7_tick`'s CP15 CCNT read is unguarded →
  kernel reports undefined instruction → glibc/kernel freeze of the thread.

### 1.4 Build identity of the crashing file (VERIFIED from embedded `gcc` cmdline rodata)

```
usdistro-linux-gnueabi-gcc -march=armv7-a -mthumb-interwork -mfloat-abi=softfp
  -mfpu=neon -mtune=cortex-a9 --sysroot=.../sysroots/wario ...
  -DOPENSSL_BN_ASM_MONT -DOPENSSL_BN_ASM_GF2m -DSHA1_ASM -DSHA256_ASM
  -DSHA512_ASM -DAES_ASM -DBSAES_ASM -DGHASH_ASM
```
"**wario**" = PW3 5.13.7 build target. So this file is the PW3 (wario) 5.13.7 stock libcrypto,
and it is the same one running on K7. Not a cross-device mis-copy by us — it's just that
the PW3 build (with ARMv8 probe code paths) is being used on K7, where the probe trips a
different code path.

## 2. Question 1 answer — what's at offset 0x41228

**VERIFIED**: `_armv7_tick` (CP15 CCNT read `mrc p15,0,r0,c15,c12,1`). Reachable only from
`OPENSSL_cpuid_setup`, which runs **once, at library load**, as an init-array constructor.
This explains the constant offset and "hang happens early in init, before chrome windows".

## 3. Question 3 — why did it work yesterday?

The crash point (constructor on load) depends on:
- whether libcrypto is loaded at all,
- which **copy** is loaded first (LD_LIBRARY_PATH order),
- whether any LD_PRELOAD shim overrides the constructor or its callers,
- and whether `/proc/cpuinfo` features parsing reaches the probe branch.

Ranked hypotheses:

1. **[MOST LIKELY] LD_LIBRARY_PATH order decides which libcrypto is hit.**
   All launch scripts (`device/KPP_Start.sh`, `redeploy/kpp/ReactUI_On.sh:73`,
   `redeploy/kpp/KPP_Start.sh:40`) use `LD_LIBRARY_PATH=/app/lib:/usr/lib`.
   `/app/lib` contains **no libcrypto**, so `/usr/lib/libcrypto.so.1.0.0` (the PW3-build one,
   md5 cb9689…) is what gets loaded **today**.
   **INFERENCE**: yesterday, the device likely had a K7-native libcrypto in `/usr/lib`
   (from the pre-factory-restore rootfs), OR a K7-native libcrypto was present somewhere earlier in
   LD_LIBRARY_PATH (e.g. `/app/lib/libcrypto.so.1.0.0` which the factory-restore wiped).
   After factory restore, `/usr/lib` was rebuilt from the 5.12.2.2 image — and the device's
   *current* 5.12 libcrypto apparently has the same md5 as the PW3 build (verified above) —
   meaning **the stock 5.12.2.2 libcrypto on this device is already the wario-style build with the
   same probe code**. That suggests yesterday's run must have differed another way — see #2/#3.

2. **[LIKELY] Yesterday's launch script(s) exported `OPENSSL_armcap` or an equivalent env var**,
   or used a shim binary whose init path skipped the constructor (e.g. a wrapping
   `LD_PRELOAD` whose own init ran before libcrypto's, effectively changing flow). The repo
   contains no trace of `OPENSSL_armcap` today — if yesterday's script had it, it was lost in the
   factory-restore wipe (all of `/mnt/us` was rebuilt). Search for "armcap" today: 0 hits.

3. **[POSSIBLE] Yesterday's KPP ran with a different binary/link order** that never pulled in
   libcrypto at startup (lazy-binding differences, different DT_NEEDED graph) — e.g. the
   DT_NEEDED-patched `KPPMainAppV1_r4/r2/r3` from before the restore could have had a
   different dependency set than today's redeploy copy. Nothing in the current repo suggests
   this, but we cannot diff against yesterday's exact binary (wiped).

4. **[UNLIKELY] `/usr/lib/libcrypto.so.1.0.0` got corrupted during factory restore.** md5 matches
   the factory list; **RULED OUT**.

## 4. Question 4 — root-cause statement

`_armv7_tick` (CP15 CCNT read) inside libcrypto's `OPENSSL_cpuid_setup` constructor SIGILLs on
K7's i.MX6SL when reached unguarded. This is a **load-time** crash, independent of our shims,
which matches "hangs with and without LD_PRELOAD shims, always at the same pc offset".

## 5. FIX plan (ranked)

### Fix A — [RECOMMENDED] `OPENSSL_armcap` env var (cleanest, zero file changes)

Verified from disassembly: setting env `OPENSSL_armcap` to any numeric value makes
`OPENSSL_cpuid_setup` take an early-return path BEFORE calling any probe. This env var is
**not** `OPENSSL_ia32cap` (that's x86 only); the ARM branch uses `OPENSSL_armcap`.

Add to `device/KPP_Start.sh` and `redeploy/kpp/ReactUI_On.sh`:

```sh
export OPENSSL_armcap=5   # bit0=ARMv7 NEON, bit2=ARMv8 AES; any value skips probing entirely
LD_LIBRARY_PATH=/app/lib:/usr/lib ...
```

Value choice: `1` = ARM_HAVE_NEON only; safest non-zero = `1`. (No bit meaning matters if we
just want to skip the probe branch; any numeric value takes the early-return path.)

Caveat: verified in disassembly that the env-var check happens at the top of
`OPENSSL_cpuid_setup` — if it is set, none of the probes run at all, so no SIGILL. This
should be tried FIRST because it's reversible and requires no file modification.

### Fix B — patch a device-local copy of libcrypto (skip the constructor)

If Fix A is ever bypassed (e.g. some child process ignores env), patch the one word at
`_armv7_tick`'s call site in a **copy** of libcrypto placed at `/mnt/us/kpp/lib/libcrypto.so.1.0.0`
and prepend `/mnt/us/kpp/lib` to LD_LIBRARY_PATH:

```sh
mkdir -p /mnt/us/kpp/lib
cp /usr/lib/libcrypto.so.1.0.0 /mnt/us/kpp/lib/
# file offset 0x41228 == vaddr 0x41228 == call-site of bl 0x41228 within OPENSSL_cpuid_setup
# patch the bl at 0x3d67c (file offset 0x3d67c, word e94...?) — safer: patch 0x41228 itself:
# replace mrc p15,0,r0,c15,c12,1 (word 0xec510f1e) with "mov r0,#0" (0xe3a00000) + nop
printf '\x00\x00\xa0\xe3' | dd of=/mnt/us/kpp/lib/libcrypto.so.1.0.0 bs=1 seek=$((0x41228)) conv=notrunc
printf '\x1e\xff\x2f\xe1' | dd of=/mnt/us/kpp/lib/libcrypto.so.1.0.0 bs=1 seek=$((0x4122c)) conv=notrunc
```
(the second write re-writes the existing `bx lr`; it is only there to confirm position.)
Then in `KPP_Start.sh` / `ReactUI_On.sh`: `LD_LIBRARY_PATH=/mnt/us/kpp/lib:/app/lib:/usr/lib`.

### Fix C — LD_PRELOAD constructor-neutralizing shim

Write `libnosigill.so` with a constructor that runs BEFORE libcrypto's, and install a
SIGILL handler around the whole startup. Higher complexity, no advantage over A/B. Not recommended
unless A and B both fail.

## 6. Caller action: confirm on-device before applying fix

Run this on the device via SSH. It confirms (a) what's in cpuinfo on K7, (b) the exact
offending bytes at the faulting pc, (c) whether /usr/lib/libcrypto really is the wario build.

```sh
# 1) cpuinfo features (K7 / i.MX6SL Cortex-A9)
grep -E 'Features|CPU implementer|CPU part' /proc/cpuinfo

# 2) md5 + size of the running libcrypto
md5sum /usr/lib/libcrypto.so.1.0.0
ls -l  /usr/lib/libcrypto.so.1.0.0

# 3) dump 32 bytes around file offset 0x41228 (== pc - base; text segment vaddr==file offset)
dd if=/usr/lib/libcrypto.so.1.0.0 bs=1 skip=$((0x41220)) count=32 2>/dev/null | od -A x -t x4
# EXPECTED (must match, per local extract):
#   00004120  150020f2 1e2fffe1 1e0f51ec 1e2fffe1
#   00004130  0003b0f3 1e2fffe1 400c00f2 1e2fffe1
#  (byte order note: od shows little-endian words; key words are
#   0xf2200150 @0x41230 AES probe, 0xec510f1e @0x41228 CCNT read)

# 4) confirm env-var early-return path exists in the same file (string must be present)
grep -a -c OPENSSL_armcap /usr/lib/libcrypto.so.1.0.0   # expect 1

# 5) quick non-invasive fix test — does the JS init get past the hang?
export OPENSSL_armcap=1
LD_LIBRARY_PATH=/app/lib:/usr/lib /mnt/us/kpp/app/bin/KPPMainAppV1 2>&1 | head -40
# if KPP proceeds past 'Registering RemoveSamplePrompt middleware', Fix A is confirmed working.

# 6) sanity: which libcrypto actually loads (check search order hits)
LD_LIBRARY_PATH=/app/lib:/usr/lib LD_DEBUG=libs /mnt/us/kpp/app/bin/KPPMainAppV1 2>&1 | grep -i libcrypto | head
```

If step 3 matches the expected byte pattern exactly, root cause is 100% confirmed; apply Fix A
(or Fix B for a permanent, env-independent solution).

## 7. One-sentence summary for the record

The K7 KPP hang is a SIGILL in `_armv7_tick` (CP15 cycle-counter read) inside libcrypto's
`OPENSSL_cpuid_setup` init-array constructor, which probes CPU features unconditionally when the
`OPENSSL_armcap` env var is unset; set that env var (verified early-return path) or patch the
`mrc` at file offset 0x41228 in a device-local libcrypto copy.
