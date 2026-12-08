/*
 * ref_hash - BSTY PoW hash computed with the GlobalBoost-Y wallet's own
 * yescrypt code (tools/ref/wallet_yescrypt, copied unmodified from
 * GlobalBoost-Y src/crypto/yescrypt). This is the consensus reference the
 * optimized core is checked against.
 *
 * Usage: ref_hash [HEADER_HEX ...]
 *        (no args: read one 160-hex-char header per line from stdin)
 * Prints the 32-byte hash as hex in raw byte order, one per line.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

/* Defined in wallet_yescrypt/yescrypt.c (unmodified wallet code). */
void yescrypt_hash(const char *input, char *output);

static int unhex(const char *s, uint8_t *out, size_t n)
{
	size_t i;
	for (i = 0; i < n; i++) {
		unsigned v;
		if (!isxdigit((unsigned char)s[2 * i]) ||
		    !isxdigit((unsigned char)s[2 * i + 1]))
			return -1;
		if (sscanf(s + 2 * i, "%2x", &v) != 1)
			return -1;
		out[i] = (uint8_t)v;
	}
	return 0;
}

static int do_one(const char *hex)
{
	uint8_t hdr[80], out[32];
	int i;
	if (strlen(hex) < 160 || unhex(hex, hdr, 80)) {
		fprintf(stderr, "bad header hex: %s\n", hex);
		return 1;
	}
	yescrypt_hash((const char *)hdr, (char *)out);
	for (i = 0; i < 32; i++)
		printf("%02x", out[i]);
	printf("\n");
	return 0;
}

int main(int argc, char **argv)
{
	int i, rc = 0;
	char line[512];
	if (argc > 1) {
		for (i = 1; i < argc; i++)
			rc |= do_one(argv[i]);
		return rc;
	}
	while (fgets(line, sizeof(line), stdin)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!line[0] || line[0] == '#')
			continue;
		rc |= do_one(line);
		fflush(stdout);
	}
	return rc;
}
