# local-engine/Makefile - the local engine, native and WASM.
#
#   make native    build/native/bgdb-cli and build/native/test_native
#   make test      build and run the native tests (needs build/*.bin, see README)
#   make test-long the native tests with the long lever comparisons (test_native --long)
#   make wasm      build/bgdb-engine.mjs + build/bgdb-engine.wasm (sources ~/emsdk/emsdk_env.sh first)
#   make bearoff-ts build/native/bearoff_ts, the two-sided bearoff table as a query tool
#   make clean
#
# Vendored sources (vendor/, at the commits NOTICE.md names) are compiled unchanged, but for
# one function that Grebe removes from PureTD's nn_eval.c (NOTICE.md). The
# match equity table is ours: -include src/met_kazaross_xg2.h shares met.h's
# MET_H guard, so HedgeHog's own table is never compiled (tools/gen_met.py).

HH      = vendor/hedgehog
PT      = vendor/puretd
OUT     = build/native

INCLUDES = -Isrc -I$(HH)/src -I$(HH) -I$(HH)/lib -I$(HH)/hwy -I$(PT)/c_inference
MET      = -include src/met_kazaross_xg2.h
CXXFLAGS = -O3 -std=c++17 -Wall -Wno-unused-function $(INCLUDES) $(MET)
CFLAGS   = -O3 -Wall -Wno-unused-function $(INCLUDES) $(MET)
LDLIBS   = -lm

# HedgeHog: board and move generation, cube decisions, Janowski.
HH_CXX = $(HH)/src/backgammon.cpp
HH_C   = $(HH)/src/cube/cube_decision.c $(HH)/src/cube/cubeful_equity.c
PT_C   = $(PT)/c_inference/nn_eval.c
OURS   = src/eval_puretd.cpp src/bearoff_os.cpp src/bgdb_engine.cpp
OURS_C = src/nn_simd.c src/outcome_rules.c
HEADERS = $(wildcard src/*.h src/*.hpp)

# Our C files keep every multiply and add a separate IEEE operation, so the
# SIMD forward pass (nn_simd.c) gives the same bits natively and in WASM.
OURS_CFLAGS = -ffp-contract=off

# The native build keeps every multiply and add separate too (no fused
# multiply-add), so it gives the same bits on every CPU and the golden files
# hold everywhere. The x86-64 baseline has no FMA instruction, so the flag
# changes no x86 result. On arm64, GCC and clang fuse by default, and
# without the flag the native tests differ from the golden files (found
# 2026-11-21 on an arm64 laptop, Grebe release plan Task 2). The WASM rules
# do not take it: WASM has no fused instruction, and the flag still changes
# the WASM file's bytes (measured the same day: 86740790… against the
# release's a8f309b2…), so `make wasm` would no longer reproduce the
# release. The research builds below keep their own flags, so the
# head-to-head runs they played still reproduce.
SAME_BITS = -ffp-contract=off

NATIVE_OBJS = $(patsubst %,$(OUT)/obj/%.o,$(notdir $(HH_CXX) $(HH_C) $(PT_C) $(OURS) $(OURS_C)))

.PHONY: native test test-long wasm clean bearoff-ts

native: $(OUT)/bgdb-cli $(OUT)/test_native

$(OUT)/obj/%.cpp.o: $(HH)/src/%.cpp $(HEADERS) | $(OUT)/obj
	$(CXX) $(CXXFLAGS) $(SAME_BITS) -c $< -o $@
# HedgeHog compiles its cube .c files as C++ (its Makefile, CUBE_C_NAMES).
$(OUT)/obj/%.c.o: $(HH)/src/cube/%.c $(HEADERS) | $(OUT)/obj
	$(CXX) $(CXXFLAGS) $(SAME_BITS) -x c++ -Wno-deprecated -c $< -o $@
$(OUT)/obj/nn_eval.c.o: $(PT_C) | $(OUT)/obj
	$(CC) $(CFLAGS) $(SAME_BITS) -c $< -o $@
$(OUT)/obj/%.cpp.o: src/%.cpp $(HEADERS) | $(OUT)/obj
	$(CXX) $(CXXFLAGS) $(SAME_BITS) -c $< -o $@
$(OUT)/obj/%.c.o: src/%.c $(HEADERS) | $(OUT)/obj
	$(CC) $(CFLAGS) $(OURS_CFLAGS) -c $< -o $@

$(OUT)/obj:
	mkdir -p $@

$(OUT)/bgdb-cli: src/cli.cpp $(NATIVE_OBJS)
	$(CXX) $(CXXFLAGS) $(SAME_BITS) $^ -o $@ $(LDLIBS)

$(OUT)/test_native: tests/test_native.cpp $(NATIVE_OBJS)
	$(CXX) $(CXXFLAGS) $(SAME_BITS) $^ -o $@ $(LDLIBS)

# The tests' inputs (the weights, the bearoff tables, the golden files) are
# read from build/, which is a build output. The public tree commits them in
# data/ (Grebe release plan Decision 7), and a file in build/ that exists in
# data/ is copied from it before the tests run. This repo has no data/, so
# DATA_INPUTS is empty here and the tests read build/ as before.
DATA_INPUTS = $(patsubst data/%,build/%,$(wildcard data/*))

build/%: data/%
	@mkdir -p build
	cp $< $@

test: $(OUT)/test_native $(DATA_INPUTS)
	$(OUT)/test_native

test-long: $(OUT)/test_native $(DATA_INPUTS)
	$(OUT)/test_native --long

# The two-sided bearoff table as a query tool (Grebe completeness plan Task
# 5): the harness's ts6 player and the build measure. The table is
# src/bearoff_ts.hpp, which the engine shares.
bearoff-ts: $(OUT)/bearoff_ts

$(OUT)/bearoff_ts: tools/bearoff_ts.cpp src/bearoff_ts.hpp | $(OUT)/obj
	$(CXX) -O2 -std=c++17 -Wall -Isrc $< -o $@

# ── WASM ──────────────────────────────────────────────────────────────

WASM_EXPORTS = _bgdb_open,_bgdb_close,_bgdb_set_bearoff,_bgdb_set_bearoff_ts,_bgdb_set_checker_method,_bgdb_set_options,_bgdb_eval_checker,_bgdb_eval_checker_part,_bgdb_eval_cube,_bgdb_best_play_0ply,_bgdb_eval_0ply,_bgdb_layout,_bgdb_sizeof_checker_result,_bgdb_sizeof_cube_result,_bgdb_sizeof_pos,_malloc,_free

wasm: build/bgdb-engine.mjs

# The same objects as the native build, compiled by Emscripten: nn_eval.c and
# our .c files as C (emcc), HedgeHog's cube .c files as C++ (em++ -x c++), the
# rest as C++.
WASM_FLAGS = -O3 -msimd128
W = build/wasm
WASM_OBJS = $(patsubst %,$(W)/%.o,$(notdir $(HH_CXX) $(HH_C) $(PT_C) $(OURS) $(OURS_C) src/wasm_glue.cpp))

$(W)/%.cpp.o: $(HH)/src/%.cpp $(HEADERS) | $(W)
	em++ $(WASM_FLAGS) $(CXXFLAGS) -c $< -o $@
$(W)/%.c.o: $(HH)/src/cube/%.c $(HEADERS) | $(W)
	em++ $(WASM_FLAGS) $(CXXFLAGS) -x c++ -Wno-deprecated -c $< -o $@
$(W)/nn_eval.c.o: $(PT_C) | $(W)
	emcc $(WASM_FLAGS) $(CFLAGS) -c $< -o $@
$(W)/%.cpp.o: src/%.cpp $(HEADERS) | $(W)
	em++ $(WASM_FLAGS) $(CXXFLAGS) -c $< -o $@
$(W)/%.c.o: src/%.c $(HEADERS) | $(W)
	emcc $(WASM_FLAGS) $(CFLAGS) $(OURS_CFLAGS) -c $< -o $@

$(W):
	mkdir -p $@

build/bgdb-engine.mjs: $(WASM_OBJS)
	em++ $(WASM_FLAGS) $^ \
	  -sMODULARIZE -sEXPORT_ES6 -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=2097152 \
	  -sENVIRONMENT=web,worker,node \
	  -sEXPORTED_FUNCTIONS=$(WASM_EXPORTS) -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32,HEAP32 \
	  -o $@

clean:
	rm -rf $(OUT) build/wasm build/bgdb-engine.mjs build/bgdb-engine.wasm
