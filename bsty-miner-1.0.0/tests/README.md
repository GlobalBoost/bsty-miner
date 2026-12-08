# Tests

| file | what it does | run with |
|---|---|---|
| `compare.c` | Hashes random headers, sequential-nonce headers and the edge-case inputs with every compiled code path and with the unmodified wallet code, and fails on any difference. | `make check` (or `build/compare COUNT SEED tests/edgefind/edge_inputs.txt`) |
| `vectors.txt` | Known-answer vectors (genesis block, upstream yespower BSTY vector, edge cases, random) with hashes from the wallet code. Embedded in the miner as `src/core/bsty_vectors.h`. | `make vectors` regenerates |
| `genesis_header.hex` | GlobalBoost-Y mainnet genesis header; its sha256d equals the wallet's hard-coded genesis hash. | `make check` |
| `edgefind/` | Instrumented copy of upstream `yespower-ref.c` plus a finder for inputs that hit the duplicate index in the final, read-only SMix2 pass (about 1 in 2,000 headers). `edge_inputs.txt` holds 16 such headers. | `gcc -O2 -I<yespower> find_edge.c yespower-ref-instrumented.c <yespower>/sha256.c` |
| `topo_test.c` | Thread placement order on synthetic topologies (2-CCD Ryzen, Intel, hybrid). | `make check` |
| `mock_pool.py`, `pool_test.sh` | Stratum pool that rebuilds headers the NOMP way and validates shares with the wallet code; the script runs the miner against it (shares, reconnect, ping, vardiff) and runs a negative control. Needs Python 3. | `make pooltest` |
