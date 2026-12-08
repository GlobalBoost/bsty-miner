/* Find 80-byte inputs that hit the duplicate-index case in the final
 * (read-only) SMix2 pass of yescrypt 0.5 / yespower 0.5 at N=2048 r=8.
 * Test-only tool; uses an instrumented copy of upstream yespower-ref.c. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "yespower.h"
extern int bsty_edge_hit;
static uint64_t s = 0x9E3779B97F4A7C15ull;
static uint64_t next(void){ uint64_t z=(s+=0x9E3779B97F4A7C15ull); z=(z^(z>>30))*0xBF58476D1CE4E5B9ull; z=(z^(z>>27))*0x94D049BB133111EBull; return z^(z>>31);}
int main(int argc, char **argv) {
	int want = argc > 1 ? atoi(argv[1]) : 8, found = 0; long tries = 0;
	if (argc > 2) s = strtoull(argv[2], 0, 0);
	while (found < want) {
		uint8_t src[80]; yespower_binary_t dst; int i;
		for (i = 0; i < 80; i += 8) { uint64_t v = next(); for (int k=0;k<8;k++) src[i+k]=(uint8_t)(v>>(8*k)); }
		yespower_params_t p = { YESPOWER_0_5, 2048, 8, src, 80 };
		bsty_edge_hit = 0; tries++;
		if (yespower_tls(src, 80, &p, &dst)) return 1;
		if (bsty_edge_hit) { found++; for (i=0;i<80;i++) printf("%02x", src[i]); printf("\n"); fflush(stdout); }
	}
	fprintf(stderr, "found %d edge cases in %ld tries\n", found, tries);
	return 0;
}
