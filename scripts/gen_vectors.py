#!/usr/bin/env python3
"""
gen_vectors.py - regenerate src/core/bsty_vectors.h from tests/vectors.txt.

Every hash is recomputed with build/ref_hash, i.e. with the GlobalBoost-Y
wallet's own yescrypt code. Add a header line to tests/vectors.txt (the
stored hash column may be a placeholder like "-") and run "make vectors".
"""
import os, subprocess, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
REF = os.path.join(ROOT, "build", "ref_hash" + (".exe" if os.name == "nt" else ""))
VEC = os.path.join(ROOT, "tests", "vectors.txt")
OUT = os.path.join(ROOT, "src", "core", "bsty_vectors.h")

rows = []
for line in open(VEC):
    line = line.strip()
    if not line or line.startswith("#"):
        continue
    hdr, _old, desc = line.split(" ", 2)
    rows.append((hdr, desc))

res = subprocess.run([REF], input="\n".join(h for h, _ in rows) + "\n",
                     capture_output=True, text=True, check=True)
hashes = res.stdout.split()
assert len(hashes) == len(rows), "ref_hash returned %d hashes" % len(hashes)

with open(VEC, "w") as f:
    f.write("# header_hex hash_hex description (hashes from the GlobalBoost-Y wallet code)\n")
    for (h, d), x in zip(rows, hashes):
        f.write("%s %s %s\n" % (h, x, d))

out = ["/*",
       " * bsty_vectors.h - known-answer vectors for the BSTY PoW hash.",
       " *",
       " * Every expected hash below was produced by the GlobalBoost-Y wallet's",
       " * own yescrypt code (tools/ref/wallet_yescrypt, unmodified copy of the",
       " * wallet's src/crypto/yescrypt) via tools/ref/ref_hash.c.",
       " * Regenerate with: make vectors",
       " *",
       " * Hashes are raw output bytes (as stored in uint256), not display order.",
       " */",
       "#ifndef BSTY_VECTORS_H", "#define BSTY_VECTORS_H", "",
       "static const struct { const char *header; const char *hash; } bsty_vectors[] = {"]
for (h, d), x in zip(rows, hashes):
    out += ["\t/* %s */" % d, '\t{ "%s",' % h, '\t  "%s" },' % x]
out += ["};", "", "#endif"]
open(OUT, "w").write("\n".join(out) + "\n")
print("wrote %d vectors to %s" % (len(rows), os.path.relpath(OUT, ROOT)))
