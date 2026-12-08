# Using the bsty-miner hash core in a cpuminer fork

The core in `src/core/` is self-contained: it has no dependency on the rest
of bsty-miner. `bsty_cpuminer.c` in this folder wraps it with the exact
function signature cpuminer-multi uses for `yescrypt_hash()`:

```c
void bsty_cpuminer_hash(const char *input, char *output, uint32_t len);
```

It picks the best SIMD path for the CPU at run time, enables hardware SHA
when present, runs the known-answer self-test once (and refuses to produce
hashes if it fails), and keeps a 2 MB scratchpad per thread, on a huge page
when the OS allows it.

This was tested by patching cpuminer-multi 1.3.7 as described below: its
benchmark went from 1.89 kH/s to 2.07 kH/s on the 2-core test machine, and
10 of 10 shares it then submitted to the validating mock pool were accepted.

## Steps (cpuminer-multi, tpruvot)

1. Build the core library from the bsty-miner folder:

   ```sh
   make lib            # produces build/libbstycore.a
   ```

2. In cpuminer-multi, edit `algo/yescrypt.c`. Declare the new function and
   point `scanhash_yescrypt` (GlobalBoost-Y only, not r8/r16/r32) at it:

   ```c
   void bsty_cpuminer_hash(const char *input, char *output, uint32_t len);

   int scanhash_yescrypt(int thr_id, struct work *work, uint32_t max_nonce,
                         uint64_t *hashes_done)
   {
       return do_scanhash(thr_id, work, max_nonce, hashes_done,
                          bsty_cpuminer_hash);
   }
   ```

3. Compile the adapter and link it plus the library into cpuminer:

   ```sh
   B=/path/to/bsty-miner
   gcc -O2 -I$B/src/core -c $B/integration/cpuminer/bsty_cpuminer.c -o bsty_cpuminer.o
   make LIBS="-lz $PWD/bsty_cpuminer.o $B/build/libbstycore.a"
   ```

   (Keep whatever was in the `LIBS =` line of cpuminer's generated
   Makefile; on most systems it is just `-lz`.)

4. Check it: `./cpuminer -a yescrypt --benchmark -t 2` prints
   `bsty: using <path> code path, SHA-256 <...>, self-test passed`.

All exported core symbols start with `bsty_`, so the library links next to
cpuminer's own SHA-256 and yescrypt code without clashes.

## Other frameworks (cpuminer-opt and similar)

cpuminer-opt calls the hash through its algo gate. Register a hash function
that calls `bsty_cpuminer_hash(input, output, 80)` (or call the core API in
`bsty_hash.h` directly: `bsty_mem_alloc()` once per thread, then
`impl->hash(&mem, header, out)` per nonce). The input is the 80-byte header
in wire order with the nonce at bytes 76..79, and the output is the 32-byte
hash in the byte order the wallet stores in `uint256`.
