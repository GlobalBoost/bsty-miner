# bsty-miner Makefile (GNU make)
#
#   make                  portable build: every SIMD code path for the target
#                         architecture is compiled in and picked at run time
#   make NATIVE=1         also add a -march=native code path (fastest on the
#                         build machine; do not copy that binary elsewhere)
#   make TLS=1            enable stratum+ssl:// (links OpenSSL)
#   make check            self-test + compare every code path with the
#                         GlobalBoost-Y wallet's own yescrypt code
#   make CC=x86_64-w64-mingw32-gcc       Windows x64 .exe from Linux
#   make CC=aarch64-linux-gnu-gcc        Linux ARM64
#
# CFLAGS defaults follow upstream yespower (-O2 -fomit-frame-pointer).

CC      ?= cc
ifeq ($(CC),cc)
CC      := gcc
endif
CFLAGS  ?= -O2 -fomit-frame-pointer
WARN    := -Wall -Wno-cpp -Wno-unused-function
STD     := -std=gnu11
DUMP    := $(shell $(CC) -dumpmachine)
BUILD   ?= build

ifneq (,$(findstring mingw,$(DUMP)))
  WINDOWS := 1
endif
ifneq (,$(findstring x86_64,$(DUMP)))
  ARCH := x86_64
else ifneq (,$(findstring aarch64,$(DUMP)))
  ARCH := arm64
else
  ARCH := other
endif

INC := -Isrc/core -Isrc/miner -Isrc/third_party -include src/core/bsty_symbols.h

# ---- hash core variants ----------------------------------------------------
ifeq ($(ARCH),x86_64)
  VARIANTS := sse2 avx xop avx512vl generic
  VFLAGS_sse2     := -msse2
  VFLAGS_avx      := -mavx
  VFLAGS_xop      := -mxop
  VFLAGS_avx512vl := -mavx512f -mavx512vl
  VFLAGS_generic  := -U__SSE2__ -U__SSE__
  SHA_HW_FLAGS    := -msha -mssse3 -msse4.1 -DBSTY_SHA_NI
else ifeq ($(ARCH),arm64)
  VARIANTS := neon generic
  VFLAGS_neon     := -DBSTY_USE_SSE2NEON -Isrc/core/neon_shim
  VFLAGS_generic  :=
  SHA_HW_FLAGS    := -march=armv8-a+crypto -DBSTY_SHA_ARM
else
  VARIANTS := generic
  VFLAGS_generic  :=
endif
ifeq ($(NATIVE),1)
  VARIANTS += native
  VFLAGS_native := -march=native
endif

CORE_OBJS := $(foreach v,$(VARIANTS),$(BUILD)/core_$(v).o) \
             $(BUILD)/bsty_hash.o $(BUILD)/sha256.o
HAVE_DEFS := $(foreach v,$(VARIANTS),-DBSTY_HAVE_$(shell echo $(v) | tr a-z A-Z))
ifneq ($(SHA_HW_FLAGS),)
  CORE_OBJS += $(BUILD)/sha_hw.o
  HAVE_DEFS += -DBSTY_HAVE_SHA_HW
endif

# ---- miner -----------------------------------------------------------------
MINER_SRCS := main.c stratum.c net.c cpu.c util.c
MINER_OBJS := $(addprefix $(BUILD)/,$(MINER_SRCS:.c=.o)) $(BUILD)/cJSON.o

LIBS := -lpthread -lm
ifeq ($(WINDOWS),1)
  EXE     := .exe
  LDFLAGS += -static
  LIBS    := -lws2_32 -lpthread -lm
  DEFS    += -D_WIN32_WINNT=0x0601
else
  ifneq (,$(findstring linux,$(DUMP)))
    LIBS += -lrt
  endif
endif
ifeq ($(TLS),1)
  DEFS += -DBSTY_WITH_TLS
  LIBS := -lssl -lcrypto $(LIBS)
endif

MINER := bsty-miner$(EXE)

.PHONY: all clean check vectors bench test-tools pooltest lib
all: $(MINER)

$(BUILD):
	@mkdir -p $(BUILD)

$(BUILD)/core_%.o: src/core/bsty_core.c src/core/bsty_hash.h src/core/yespower/yespower-opt.c | $(BUILD)
	$(CC) $(CFLAGS) $(STD) $(WARN) $(INC) $(VFLAGS_$*) -DBSTY_VARIANT=$* -c $< -o $@

$(BUILD)/bsty_hash.o: src/core/bsty_hash.c src/core/bsty_hash.h src/core/bsty_vectors.h | $(BUILD)
	$(CC) $(CFLAGS) $(STD) $(WARN) $(INC) $(HAVE_DEFS) -c $< -o $@

$(BUILD)/sha256.o: src/core/yespower/sha256.c | $(BUILD)
	$(CC) $(CFLAGS) $(STD) $(WARN) $(INC) -c $< -o $@

$(BUILD)/sha_hw.o: src/core/bsty_sha_hw.c | $(BUILD)
	$(CC) $(CFLAGS) $(STD) $(WARN) $(INC) $(SHA_HW_FLAGS) -c $< -o $@

$(BUILD)/%.o: src/miner/%.c src/miner/miner.h src/miner/util.h | $(BUILD)
	$(CC) $(CFLAGS) $(STD) $(WARN) $(INC) $(DEFS) -c $< -o $@

$(BUILD)/cJSON.o: src/third_party/cJSON.c | $(BUILD)
	$(CC) $(CFLAGS) $(STD) -w -c $< -o $@

$(MINER): $(CORE_OBJS) $(MINER_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

# ---- static library of the hash core (for other miners) --------------------
$(BUILD)/libbstycore.a: $(CORE_OBJS)
	$(AR) rcs $@ $^

lib: $(BUILD)/libbstycore.a

# ---- verification tools (reference = unmodified wallet code) ---------------
$(BUILD)/wallet_yescrypt.o: tools/ref/wallet_yescrypt/yescrypt.c | $(BUILD)
	$(CC) $(CFLAGS) -w -c $< -o $@

$(BUILD)/ref_hash$(EXE): tools/ref/ref_hash.c $(BUILD)/wallet_yescrypt.o
	$(CC) $(CFLAGS) $(WARN) -o $@ $^

$(BUILD)/compare$(EXE): tests/compare.c $(CORE_OBJS) $(BUILD)/wallet_yescrypt.o
	$(CC) $(CFLAGS) $(STD) $(WARN) $(INC) -o $@ $^ $(LIBS)

# shared library of the wallet code, used by tests/mock_pool.py
$(BUILD)/libwallet_yescrypt.so: tools/ref/wallet_yescrypt/yescrypt.c | $(BUILD)
	$(CC) $(CFLAGS) -w -fPIC -shared -o $@ $<

$(BUILD)/topo_test$(EXE): tests/topo_test.c src/miner/cpu.c | $(BUILD)
	$(CC) $(CFLAGS) $(STD) -Wall -Wno-unused-function $(INC) $(DEFS) -o $@ $<

test-tools: $(BUILD)/ref_hash$(EXE) $(BUILD)/compare$(EXE) $(BUILD)/topo_test$(EXE)

# end-to-end: miner against a mock pool that validates shares with wallet code
POOL_PORT ?= 39333
pooltest: $(MINER) $(BUILD)/libwallet_yescrypt.so
	tests/pool_test.sh $(POOL_PORT)

CHECK_COUNT ?= 2000
check: $(MINER) test-tools
	./$(MINER) --selftest
	./$(BUILD)/topo_test$(EXE)
	./$(BUILD)/compare$(EXE) $(CHECK_COUNT) 1 tests/edgefind/edge_inputs.txt
	@echo "Genesis block PoW (must say OK):"
	./$(MINER) --check-header $$(cat tests/genesis_header.hex)

# regenerate the embedded self-test vectors with the wallet's own code
vectors: $(BUILD)/ref_hash$(EXE)
	python3 scripts/gen_vectors.py

bench: $(MINER)
	./$(MINER) --benchmark --bench-time 60

clean:
	rm -rf $(BUILD) bsty-miner bsty-miner.exe
