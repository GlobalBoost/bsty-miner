Prebuilt bsty-miner 1.0.0 binaries (built 2026-12-07 from this source tree)

bsty-miner-linux-x86_64       Linux x86-64. All SIMD code paths, picked at run time.
                              Needs glibc 2.34+ (Ubuntu 22.04+, Debian 12+, Fedora 35+).
bsty-miner-linux-x86_64-tls   Same, plus stratum+ssl:// support. Also needs OpenSSL 3 (libssl3).
bsty-miner-linux-arm64        Linux ARM64 (NEON and portable paths, ARMv8 SHA2 when present).
                              Needs glibc 2.34+ (Raspberry Pi OS Bookworm 64-bit, Ubuntu 22.04+).
bsty-miner-windows-x64.exe    Windows 10/11 x64, statically linked (no DLLs). Built with
                              MinGW-w64; it could not be run in the build environment,
                              see README.md section 7.

First run on any machine:
    ./bsty-miner-linux-x86_64 --selftest        (Windows: bsty-miner-windows-x64.exe --selftest)
The miner also runs this self-test on every start and refuses to mine if it fails.

On Linux: chmod +x bsty-miner-linux-* if your unzip tool dropped the execute bit.
Checksums: SHA256SUMS. For the fastest build on one particular PC, compile from
source with "make NATIVE=1" (see README.md).
