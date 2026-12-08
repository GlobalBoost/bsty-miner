/*
 * bsty_cpuminer.c - drop-in GlobalBoost-Y (BSTY) PoW hash for
 * cpuminer-multi / cpuminer-opt style miners.
 *
 * Same signature as cpuminer-multi's yescrypt_hash(), so the only change
 * needed in the host miner is which function scanhash calls. Uses the
 * optimized bsty-miner core (runtime SIMD dispatch, hardware SHA, per-thread
 * 2 MB scratchpad on a huge page when available, no per-hash allocation).
 *
 * See integration/cpuminer/README.md for step-by-step instructions.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>

#include "bsty_hash.h"

static const bsty_impl_t *bsty_sel;
static int bsty_ok;
static pthread_once_t bsty_once = PTHREAD_ONCE_INIT;

static void bsty_init_once(void)
{
	bsty_mem_t m;
	const char *hw = bsty_sha_hw_enable(1);
	bsty_sel = bsty_impl_best();
	if (!bsty_sel || bsty_mem_alloc(&m, BSTY_HUGEPAGES_OFF)) {
		fprintf(stderr, "bsty: no usable implementation or out of memory\n");
		return;
	}
	if (bsty_selftest(bsty_sel, &m)) {
		fprintf(stderr, "bsty: SELF-TEST FAILED for %s, refusing to hash\n",
		    bsty_sel->name);
	} else {
		bsty_ok = 1;
		fprintf(stderr, "bsty: using %s code path, SHA-256 %s, self-test passed\n",
		    bsty_sel->name, hw ? hw : "portable");
	}
	bsty_mem_free(&m);
}

/* Optional: call once from main() before starting miner threads. */
void bsty_cpuminer_init(void)
{
	pthread_once(&bsty_once, bsty_init_once);
}

/* input: 80-byte header (cpuminer "endiandata"); output: 32-byte hash. */
void bsty_cpuminer_hash(const char *input, char *output, uint32_t len)
{
	static __thread bsty_mem_t mem;
	static __thread int ready;

	pthread_once(&bsty_once, bsty_init_once);
	if (!bsty_ok || len != BSTY_HEADER_SIZE) {
		memset(output, 0xff, BSTY_HASH_SIZE);   /* never meets a target */
		return;
	}
	if (!ready) {
		if (bsty_mem_alloc(&mem, BSTY_HUGEPAGES_AUTO)) {
			memset(output, 0xff, BSTY_HASH_SIZE);
			return;
		}
		ready = 1;
	}
	bsty_sel->hash(&mem, (const uint8_t *)input, (uint8_t *)output);
}
