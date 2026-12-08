# bsty-miner

A multi-threaded CPU miner for **GlobalBoost-Y (BSTY)** that computes the
coin's original yescrypt proof of work bit for bit, using openwall's
optimized yespower code as the hashing engine.

* Hash core: openwall **yespower 0.5 mode**, the optimized re-implementation
  of yescrypt 0.5, with SSE2, AVX, XOP and AVX-512VL code paths on x86-64
  and NEON on ARM64, picked at run time. Hardware SHA-256 (SHA-NI / ARMv8
  SHA2) for the PBKDF2 and HMAC steps.
* Memory: one 2 MB scratchpad per thread, allocated once, on a 2 MB huge
  page when the OS allows it (Linux hugetlbfs or THP, Windows large pages).
* Threads: one per logical CPU by default, pinned in "one per physical core
  first, spread across L3 domains (CCDs), then SMT siblings" order. Thread
  count, CPU list and priority are command-line options and can be changed
  while mining.
* Stratum v1 with failover pools, optional TLS, vardiff, extranonce changes,
  reconnect handling. Command line is compatible with
  `cpuminer -a yescrypt`.
* Benchmark, code-path comparison and thread-count sweep modes.
* Safety: every code path is checked against the wallet's own test vectors
  at startup (the miner refuses to run on a mismatch), and every share is
  re-hashed with a second, independent code path before it is submitted.

---

## 1. What is computed, and how correctness was established

BSTY's PoW (`GetPoWHash()` in the GlobalBoost-Y wallet, `src/crypto/yescrypt`):

| parameter | value |
|---|---|
| N, r, p, t | 2048, 8, 1, 0 |
| flags | `YESCRYPT_RW \| YESCRYPT_PWXFORM` (yescrypt 0.5, PWXsimple 2, PWXgather 4, PWXrounds 6, Swidth 8) |
| password, salt | both the 80-byte serialized block header |
| output | 32 bytes |

**The BSTY quirk.** Stock yescrypt 0.5 finishes with
`ClientKey = HMAC-SHA256(key = output, msg = "Client Key")` and
`result = SHA256(ClientKey)`. The GlobalBoost-Y wallet changed the HMAC
message to the **salt, i.e. the block header itself**. That is exactly
yespower 0.5 with the personalization string set to the header, which is
what this miner computes (`src/core/bsty_core.c`). Upstream yespower even
ships a "BSTY" test vector for this mode, and the wallet code reproduces it.

Evidence collected while building this (all reproducible with the included
tools):

| check | result |
|---|---|
| Every code path vs the **unmodified wallet code** (`tools/ref/wallet_yescrypt`), 125,016 headers on x86-64 (random headers, sequential nonces like real mining, 16 inputs that hit the rare duplicate-index case in the final SMix2 pass) | 0 mismatches |
| Same on ARM64 (NEON and portable paths, under qemu), 15,016 headers | 0 mismatches |
| With and without hardware SHA, all paths, embedded wallet vectors | all pass |
| Mainnet genesis block (nonce 237174): header bytes reproduce the wallet's genesis hash `2e2805...5adf`; PoW = `00000f5149...` which is below its nBits target `0x1e0ffff0` | OK |
| Wallet code vs upstream yespower BSTY test vector | identical |
| End to end: miner vs a mock pool that rebuilds each header the way NOMP pools do and checks it with the wallet code | 36/36 accepted, reconnect, pings, vardiff all handled |
| Negative control: same test with deliberately wrong share targets | pool rejects weak shares as expected |
| Stock cpuminer-multi (known to work on real BSTY pools) against the same mock pool | 16/16 accepted, so the mock matches real-pool header rules |

## 2. Building

Requirements: GCC (or Clang) with C11, GNU make. No external libraries
unless you want TLS (OpenSSL).

### Linux x86-64

```sh
sudo apt install build-essential          # Debian/Ubuntu; use your distro's equivalent
make -j"$(nproc)"                          # portable: all SIMD paths, chosen at run time
make check                                 # self-test + compare with the wallet code
```

Maximum speed on the machine you build on:

```sh
make clean && make -j"$(nproc)" NATIVE=1
```

`NATIVE=1` adds a `-march=native` code path that is preferred automatically.
Do not copy that binary to a different CPU. The portable build already
contains tuned SSE2, AVX, XOP and AVX-512VL paths, so the difference is
usually small (under 1% on the test machine); use `--impl all` to see.

With TLS (`stratum+ssl://` pools): `sudo apt install libssl-dev`, then `make TLS=1`.

Compiler flags: the default is upstream yespower's `-O2 -fomit-frame-pointer`.
`-O3` measured within noise of `-O2`, and Clang was about 2% slower than GCC
here, so GCC is recommended. Override with `make CFLAGS="..."` if you want
to experiment.

### Linux ARM64 (Raspberry Pi 4/5, Ampere, Graviton, ...)

On the device: `make -j"$(nproc)"` (same commands as above). It builds a
NEON path (yespower's SSE2 code mapped to NEON through sse2neon) and the
portable C path, and uses ARMv8 SHA2 instructions when the CPU has them.
Run `./bsty-miner --impl all` once: whichever path is faster on your board
can then be forced with `--impl neon` or `--impl generic`.

Cross-compiling from x86-64 Linux: `make CC=aarch64-linux-gnu-gcc`.

### Windows x64

Option A, MSYS2 (native build on Windows):

1. Install MSYS2 from https://www.msys2.org and open the **MSYS2 UCRT64** shell.
2. `pacman -S --needed mingw-w64-ucrt-x86_64-gcc make`
3. In the bsty-miner folder: `make -j4` (produces `bsty-miner.exe`; add
   `NATIVE=1` for a build tuned to that PC).
4. `./bsty-miner.exe --selftest`

Option B, cross-compile from Linux (Debian/Ubuntu):

```sh
sudo apt install gcc-mingw-w64-x86-64 g++-mingw-w64-x86-64
make CC=x86_64-w64-mingw32-gcc-posix BUILD=build-win
```

The result is a single statically linked `bsty-miner.exe` (no DLLs). TLS is
not enabled in Windows builds by default.

## 3. Mining

Replace the pool address and your BSTY address:

```sh
./bsty-miner -a yescrypt -o stratum+tcp://POOL_HOST:PORT -u YOUR_BSTY_ADDRESS.rig1 -p x
```

Windows (Command Prompt or PowerShell):

```bat
bsty-miner.exe -a yescrypt -o stratum+tcp://POOL_HOST:PORT -u YOUR_BSTY_ADDRESS.rig1 -p x
```

More examples:

```sh
# failover: second -o is used if the first keeps failing
./bsty-miner -o stratum+tcp://pool-a.example:3333 -u ADDR.rig1 -p x \
             -o stratum+tcp://pool-b.example:3333 -u ADDR.rig1 -p x

# TLS pool (TLS=1 build), verifying the certificate
./bsty-miner -o stratum+ssl://pool.example:3443 -u ADDR.rig1 -p x --tls-verify

# 8 threads on the first 8 physical cores, normal priority
./bsty-miner -o ... -u ... -t 8 --cpu-priority 2

# explicit placement, e.g. CCD 0 cores and their SMT siblings on a 16-core Ryzen
./bsty-miner -o ... -u ... --cpu-list 0-7,16-23
```

The algorithm name on pools is **yescrypt**. The official GlobalBoost
announcement thread lists Mining-Dutch and zpool among BSTY pools; take the
current host, port and user/password format from the pool's own "getting
started" page (some multi-coin pools use the password field for options).

`-u` is usually `ADDRESS.WORKERNAME`. Existing `cpuminer -a yescrypt ...`
command lines work unchanged (`-a`, `-o`, `-u`, `-p`, `-O`, `-t`, `-f`,
`-T`, `-R`, `-q`, `-D`, `--cpu-affinity`, `--cpu-priority`, `--benchmark`).

### Output

Real output from the end-to-end test (2-core test machine, mock pool with a
deliberately easy network target, hence the block candidates):

```
[19:18:44] Hash code path: avx512vl (x86-64 AVX-512VL rotates), SHA-256: SHA-NI, self-test passed
[19:18:44] 2 mining threads, CPUs: 0,1, priority 0
[19:18:44] Scratchpad memory (2 MB per thread): 0 hugetlb, 2 THP, 0 large-page, 0 regular 4 KB
[19:18:44] Connected to stratum+tcp://127.0.0.1:39333
[19:18:44] Authorized as SbstyTestAddress.rig1
[19:18:44] Stratum difficulty set to 0.05
[19:18:44] New job 1: block 1500001, diff 0.05 (clean)
[19:18:52] accepted: 3/3 (100.00%), share diff 0.08 (pool 0.05), 2.10 kH/s
[19:18:55] Stratum connection closed by pool
[19:18:57] Connected to stratum+tcp://127.0.0.1:39333
[19:19:01] accepted: 9/9 (100.00%), share diff 4.246 (pool 0.05), 1.83 kH/s  BLOCK CANDIDATE
[19:19:04] Hashrate 1.87 kH/s (1m), 1.87 kH/s (15m) | shares 11/11 accepted, 1 stale | efficiency 91.7% | pool-side est. 1.80 kH/s | up 0m20s
```

(The share found just before the forced disconnect belonged to the old
session, so it was counted as stale and not submitted; that is why
efficiency shows 91.7% there.)

* **efficiency** = accepted / (accepted + rejected + stale dropped).
* **pool-side est.** is the hashrate implied by accepted shares and their
  difficulty, i.e. roughly what the pool will show. It converges to the
  local hashrate over time; a large persistent gap means shares are being
  lost (check rejects, stale count and network).
* `BLOCK CANDIDATE` marks a share that also met the network target.

### Keyboard commands while mining

Type a command and press Enter (works in a terminal; disable with `--no-console`):

| command | effect |
|---|---|
| `h` (or just Enter) | hashrate and shares now |
| `s` | per-thread hashrates and CPUs |
| `t 12` | run 12 threads (up to the number of logical CPUs, or `-t` if higher) |
| `p 0-7,16-23` | re-pin threads to these CPUs |
| `p auto` / `p off` | default placement / no pinning |
| `q` | quit (Ctrl+C also works) |

## 4. Tuning for maximum hashrate

1. **Pick the code path.** `./bsty-miner --impl all --bench-time 20` benchmarks
   every path your CPU supports and prints the fastest. The default choice
   (native > XOP > AVX-512VL > AVX > SSE2) is usually right; differences
   between AVX and SSE2 are a few percent at most.

2. **Pick the thread count.** `./bsty-miner --bench-sweep` tries 1 thread,
   half the cores, all physical cores, physical plus half the SMT siblings,
   and all logical CPUs, then prints the best `-t`. yescrypt at these
   settings is latency bound (pwxform multiply and S-box lookups), so SMT
   usually helps, but the 2 MB per thread working set competes for L3: on a
   CPU whose L3 is smaller than 2 MB x logical CPUs, fewer threads can win.
   Measure rather than guess.

3. **Huge pages.** Each thread's 2 MB scratchpad is randomly accessed; on a
   2 MB page it costs one TLB entry instead of 512.

   *Linux, explicit (best):* reserve one page per thread (plus a spare):

   ```sh
   sudo sysctl -w vm.nr_hugepages=34        # e.g. 32 threads + 2
   echo vm.nr_hugepages=34 | sudo tee /etc/sysctl.d/90-bsty.conf   # persistent
   ```

   *Linux, automatic:* if none are reserved the miner uses transparent huge
   pages when `/sys/kernel/mm/transparent_hugepage/enabled` is `madvise` or
   `always` (the default on most distributions).

   *Windows:* the miner uses large pages when the account has the
   **Lock pages in memory** right: run `secpol.msc` > Local Policies > User
   Rights Assignment > Lock pages in memory > add your user, then sign out
   and back in. On administrator accounts start the miner from an elevated
   ("Run as administrator") prompt. Without the right it falls back to
   normal pages silently.

   The startup line `Scratchpad memory (2 MB per thread): ...` shows what you
   got. `--no-hugepages` turns this off for comparison.

4. **Affinity.** Threads are pinned when the OS reports the CPU topology
   (Linux sysfs, Windows `GetLogicalProcessorInformationEx`). The order is
   one thread per physical core first, alternating between L3 domains (CCDs
   on multi-CCD Ryzen, so 8 threads on a 7950X become 4 per CCD), then SMT
   siblings. So `-t <physical cores>` gives exactly one thread per core
   without needing a CPU list. `--show-topology` prints the detected layout
   and order. `--no-affinity` leaves placement to the OS.

5. **Priority.** The default is idle priority (like cpuminer), which does
   not lower hashrate on an otherwise idle machine but keeps the desktop
   responsive. On a dedicated rig `--cpu-priority 2` (normal) avoids losing
   time to background jobs.

6. **Do not oversubscribe.** More threads than logical CPUs always loses.

## 5. Verifying hashes yourself

Everything below uses the GlobalBoost-Y wallet's own yescrypt code, copied
unmodified into `tools/ref/wallet_yescrypt`, as the reference.

```sh
make check                    # self-test of every path, wallet comparison on
                              # 2,000+ headers incl. edge cases, genesis PoW
make check CHECK_COUNT=100000 # longer comparison
```

Compare one header (80 bytes, 160 hex characters, nonce in the last 4 bytes,
little-endian):

```sh
H=0100000000000000000000000000000000000000000000000000000000000000000000001c89def5954058ec8e08068c6b20eabd844d9a8181e2bf16f688323dd315d7ace0260e54f0ff0f1e769e0300
./bsty-miner --hash $H        # optimized core
./build/ref_hash $H           # wallet code; the raw bytes line must match
./bsty-miner --check-header $H   # also checks the hash against the header's nBits
```

Check against real blocks from your own node (strongest test, since every
block on the chain passed the wallet's consensus check):

```sh
# Linux/macOS; uses globalboost-cli, default 200 recent + 100 spread over the chain
scripts/verify_chain.sh 200 100
CLI="globalboost-cli -datadir=/data/bsty" scripts/verify_chain.sh 1000 500
```

```powershell
# Windows PowerShell
.\scripts\verify_chain.ps1 -Recent 200 -Spread 100 -Cli "C:\GlobalBoost\globalboost-cli.exe"
```

Every line must read `OK`; the script exits non-zero if any block fails.
A wrong hash function would fail essentially every block.

End-to-end pool simulation (Linux, Python 3): `make pooltest`.

Inside the miner, two guards stay on all the time: the startup self-test
(the miner exits if the selected code path does not reproduce the wallet's
hashes) and share double-checking (each share is re-hashed with the portable
C path before submission; a mismatch, for example from an unstable
overclock, is logged and the share is dropped). `--no-verify-shares` turns
the second guard off; it costs one extra hash per share, which is
negligible.

## 6. Performance

Measured while building this, on a 2-vCPU Intel Xeon VM (AVX-512, SHA-NI,
4 MB L2 per core), GCC 13.3:

| | hashrate |
|---|---|
| wallet yescrypt code, 1 thread, `-O2` | 914 H/s |
| wallet yescrypt code, 1 thread, `-O2 -march=native` | 928 H/s |
| **bsty-miner core, 1 thread** | **1,018 to 1,030 H/s (about +10 to 12%)** |
| stock cpuminer-multi 1.3.7 `-a yescrypt`, built `-O2 -march=native`, 2 threads | 1.89 kH/s |
| cpuminer-multi with this core dropped in (section 8), 2 threads | 2.07 kH/s |
| **bsty-miner, 2 threads** | **2.07 to 2.09 kH/s (about +10% over stock cpuminer)** |

Where the gain comes from (bsty-miner, 2 threads):

| configuration | kH/s |
|---|---|
| SSE2 path, no hardware SHA, no huge pages, no pinning | 1.94 |
| SSE2 path, everything else on | 1.96 |
| AVX-512VL path (default on this CPU), everything on | 2.09 |
| same, without SHA-NI | 2.04 |
| same, without huge pages | 2.05 |

What to expect elsewhere:

* The yespower 0.5 engine is the main, CPU-independent gain. Upstream
  describes it as a few percent; here the SSE2 path alone was 3 to 7% faster
  than the wallet/cpuminer yescrypt code (depending on how that baseline was
  compiled), and the AVX-512VL path added about 6% more.
* Hardware SHA adds 1 to 2.5% wherever SHA-NI exists (all AMD Zen, Intel
  Ice Lake and later, most ARM64 chips).
* Huge pages and pinning matter **more** on desktop CPUs than on this VM:
  here the 2 MB scratchpad fits in each core's private L2, while on Ryzen
  (512 KB to 1 MB L2) and most Intel desktop parts it lives in L3, where TLB
  misses and cross-CCD scheduling cost more. Expect anything from a few
  percent to the low teens in total over a basic cpuminer build, depending
  on CPU, thread count and memory setup. Measure with `--benchmark`,
  `--impl all` and `--bench-sweep` on your hardware.
* Nothing here changes the algorithm, so no setting can make shares
  invalid; the self-test and share double-check enforce that.

## 7. Compatibility notes and caveats

* **Difficulty scale.** Share targets use the same convention as
  `cpuminer -a yescrypt` (pool difficulty 1 = target `0x0000ffff << 224`).
  This is what yescrypt pools expect. If a pool documents a different scale,
  `-f/--diff-factor` adjusts it; a wrong factor shows up immediately as
  "low difficulty" rejects or a pool-side hashrate far from the local one.
* Stratum only. No getblocktemplate (solo mining against the wallet); point
  the miner at a pool or at a solo stratum proxy.
* `client.reconnect` from a pool is honoured, but the miner reconnects to
  the pool you configured, not to a host the message names.
* TLS certificate verification is off unless `--tls-verify` is given (many
  pools use self-signed certificates).
* **Windows build:** compiled cleanly with MinGW-w64 GCC 13 (static .exe),
  but it could not be executed in the build environment (Wine crashed even
  on a trivial program there). The Windows-specific code paths (topology,
  large pages, Winsock, console) are therefore untested at run time. Run
  `bsty-miner.exe --selftest` and `--benchmark` first; the startup self-test
  protects against wrong hashes in any case.
* **ARM64:** correctness verified under qemu emulation; speed was not
  measured on real ARM hardware. Compare `--impl neon` and `--impl generic`
  with `--impl all` on your device.
* Windows Defender and other antivirus tools routinely flag CPU miners as
  "potentially unwanted" (for example `PUA:Win32/CoinMiner`), including ones
  you build yourself. If that happens, allow the file or add an exclusion
  for the miner folder.
* The XOP path (AMD FX/Bulldozer family) is compiled in but could not be run
  here; it is only selected on CPUs that report XOP, and it passes through
  the same startup self-test.
* macOS is not a target (no thread affinity API); it may build as a generic
  Unix program without pinning.

## 8. Using the hash core in another miner

`src/core/` is a standalone module (`bsty_hash.h` is the whole API). Build
it as a static library with `make lib` (`build/libbstycore.a`). For
cpuminer-multi and similar forks there is a drop-in adapter with the same
signature as cpuminer's `yescrypt_hash()`: see
`integration/cpuminer/README.md`. All exported symbols are `bsty_`-prefixed,
so it links next to a miner's own SHA-256/yescrypt code.

```c
#include "bsty_hash.h"
bsty_sha_hw_enable(1);                          /* once, before threads */
const bsty_impl_t *impl = bsty_impl_best();     /* or bsty_impl_by_name("sse2") */
bsty_mem_t mem;  bsty_mem_alloc(&mem, BSTY_HUGEPAGES_AUTO);   /* once per thread */
bsty_selftest(impl, &mem);                      /* 0 = matches wallet vectors */
impl->hash(&mem, header80, hash32);             /* per nonce, no allocation */
```

## 9. Project layout

```
src/core/                 hash core (no miner dependencies)
  bsty_core.c             BSTY front end over yespower; compiled once per SIMD path
  bsty_hash.c/.h          API, runtime CPU dispatch, huge-page memory, self-test
  bsty_sha_hw.c           SHA-NI / ARMv8 SHA2 block compression
  bsty_vectors.h          known-answer vectors generated with the wallet code
  bsty_symbols.h          bsty_ prefix for vendored SHA symbols
  yespower/               openwall yespower, vendored (see LOCAL_CHANGES)
  neon_shim/              maps SSE2 intrinsics to NEON on ARM64
src/miner/                stratum client, threads, CPU topology, CLI
src/third_party/          cJSON, sse2neon
tools/ref/                unmodified wallet yescrypt + ref_hash CLI (reference)
tests/                    compare.c, mock_pool.py, pool_test.sh, vectors, edge cases
scripts/                  verify_chain.sh/.ps1 (check against your node), gen_vectors.py
integration/cpuminer/     drop-in adapter for cpuminer forks
```

Licenses: see `LICENSE` (MIT for bsty-miner's own code; the vendored
components keep their permissive licenses).
