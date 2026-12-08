/*
 * compare - bit-for-bit comparison of every compiled BSTY hash
 * implementation against the GlobalBoost-Y wallet's own yescrypt code.
 *
 * Usage: compare [RANDOM_COUNT] [SEED] [EDGE_FILE]
 *   Checks: embedded vectors, every header in EDGE_FILE (one hex header
 *   per line), RANDOM_COUNT random headers, and RANDOM_COUNT/4 headers
 *   that differ only in an incrementing nonce (what a miner does).
 *   Exits non-zero on any mismatch.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>

#include "bsty_hash.h"

void yescrypt_hash(const char *input, char *output); /* wallet code */

typedef struct {
	int tid, nthreads;
	long count;
	uint64_t seed;
	long checked, mismatches;
	int nimpl;
	const bsty_impl_t *impls;
} job_t;

static uint64_t splitmix(uint64_t *s)
{
	uint64_t z = (*s += 0x9E3779B97F4A7C15ull);
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
	z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
	return z ^ (z >> 31);
}

static int check_one(job_t *j, bsty_mem_t *m, const uint8_t hdr[80])
{
	uint8_t ref[32], got[32];
	int i, bad = 0;
	yescrypt_hash((const char *)hdr, (char *)ref);
	for (i = 0; i < j->nimpl; i++) {
		if (!j->impls[i].supported())
			continue;
		j->impls[i].hash(m, hdr, got);
		if (memcmp(ref, got, 32)) {
			int k;
			bad = 1;
			fprintf(stderr, "MISMATCH impl=%s header=", j->impls[i].name);
			for (k = 0; k < 80; k++) fprintf(stderr, "%02x", hdr[k]);
			fprintf(stderr, "\n");
		}
	}
	j->checked++;
	j->mismatches += bad;
	return bad;
}

static void *worker(void *arg)
{
	job_t *j = (job_t *)arg;
	bsty_mem_t m;
	uint64_t s = j->seed + 1000003ull * (uint64_t)j->tid;
	uint8_t hdr[80];
	long n;
	if (bsty_mem_alloc(&m, BSTY_HUGEPAGES_AUTO)) {
		perror("bsty_mem_alloc");
		exit(2);
	}
	/* random headers */
	for (n = j->tid; n < j->count; n += j->nthreads) {
		int k;
		for (k = 0; k < 80; k += 8) {
			uint64_t v = splitmix(&s);
			memcpy(hdr + k, &v, 8);
		}
		check_one(j, &m, hdr);
	}
	/* mining-like: fixed 76-byte prefix, sequential nonces */
	{
		uint32_t nonce;
		int k;
		for (k = 0; k < 80; k += 8) {
			uint64_t v = splitmix(&s);
			memcpy(hdr + k, &v, 8);
		}
		nonce = (uint32_t)splitmix(&s);
		for (n = 0; n < j->count / 4 / j->nthreads; n++, nonce++) {
			hdr[76] = (uint8_t)nonce; hdr[77] = (uint8_t)(nonce >> 8);
			hdr[78] = (uint8_t)(nonce >> 16); hdr[79] = (uint8_t)(nonce >> 24);
			check_one(j, &m, hdr);
		}
	}
	bsty_mem_free(&m);
	return NULL;
}

int main(int argc, char **argv)
{
	long count = argc > 1 ? atol(argv[1]) : 2000;
	uint64_t seed = argc > 2 ? strtoull(argv[2], NULL, 0) : 12345;
	const char *edge = argc > 3 ? argv[3] : NULL;
	int nimpl, i, nthreads = 2;
	const bsty_impl_t *impls = bsty_impl_list(&nimpl);
	bsty_mem_t m;
	long total = 0, bad = 0;
	job_t jobs[64];
	pthread_t th[64];
	char *env = getenv("THREADS");

	if (env) nthreads = atoi(env);
	if (nthreads < 1 || nthreads > 64) nthreads = 2;

	{
		const char *hw = bsty_sha_hw_enable(getenv("NO_SHA_HW") ? 0 : 1);
		printf("SHA-256 compression: %s\n", hw ? hw : "portable C");
	}
	printf("CPU features: %s\n", bsty_cpu_features());
	printf("Implementations:");
	for (i = 0; i < nimpl; i++)
		printf(" %s%s", impls[i].name, impls[i].supported() ? "" : "(unsupported here, skipped)");
	printf("\n");

	if (bsty_mem_alloc(&m, BSTY_HUGEPAGES_AUTO)) {
		perror("alloc");
		return 2;
	}
	printf("V memory: %s\n", bsty_pages_name(m.pages));

	/* 1. embedded vectors */
	for (i = 0; i < nimpl; i++) {
		int f;
		if (!impls[i].supported())
			continue;
		f = bsty_selftest(&impls[i], &m);
		printf("self-test %-9s %s\n", impls[i].name, f ? "FAIL" : "ok");
		bad += f;
	}

	/* 2. edge cases */
	if (edge) {
		FILE *fp = fopen(edge, "r");
		char line[256];
		job_t j;
		memset(&j, 0, sizeof(j));
		j.impls = impls; j.nimpl = nimpl;
		if (!fp) { perror(edge); return 2; }
		while (fgets(line, sizeof(line), fp)) {
			uint8_t hdr[80];
			int k;
			unsigned v;
			if (strlen(line) < 160) continue;
			for (k = 0; k < 80; k++) { sscanf(line + 2 * k, "%2x", &v); hdr[k] = (uint8_t)v; }
			check_one(&j, &m, hdr);
		}
		fclose(fp);
		printf("edge cases: %ld checked, %ld mismatching\n", j.checked, j.mismatches);
		total += j.checked; bad += j.mismatches;
	}
	bsty_mem_free(&m);

	/* 3. random + sequential nonce */
	for (i = 0; i < nthreads; i++) {
		memset(&jobs[i], 0, sizeof(jobs[i]));
		jobs[i].tid = i; jobs[i].nthreads = nthreads; jobs[i].count = count;
		jobs[i].seed = seed; jobs[i].impls = impls; jobs[i].nimpl = nimpl;
		pthread_create(&th[i], NULL, worker, &jobs[i]);
	}
	{
		long c = 0, b = 0;
		for (i = 0; i < nthreads; i++) {
			pthread_join(th[i], NULL);
			c += jobs[i].checked; b += jobs[i].mismatches;
		}
		printf("random + sequential-nonce headers: %ld checked, %ld mismatching\n", c, b);
		total += c; bad += b;
	}
	printf("TOTAL: %ld headers x each supported impl, %ld mismatches -> %s\n",
	    total, bad, bad ? "FAILED" : "PASSED");
	return bad ? 1 : 0;
}
