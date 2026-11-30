#!/usr/bin/env bash
# mayhem/build.sh — builds libscopehal + libscopeprotocols (the `lib` submodule, fetched by the
# Dockerfile at the recorded gitlink commit into $SCOPEHAL_SRC) with the fuzz flags, the harnesses in
# mayhem/harnesses/, and the oracle build used by mayhem/test.sh (same libs, normal flags).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SCOPEHAL_SRC:?SCOPEHAL_SRC must point at the scopehal (lib submodule) source}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS
cd "$SRC"
B="$SRC/mayhem/build-fuzz"
T="$SRC/mayhem/build-test"
mkdir -p "$B" "$T"

# Sancov on the libraries too (fuzzer-no-link) so libFuzzer/Mayhem see coverage of the parsers.
COV=""
[ -n "$SANITIZER_FLAGS" ] && COV="-fsanitize=fuzzer-no-link"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$B/standalone_main.o"
# LeakSanitizer off for every fuzz + standalone binary (leaks are not the bug class we fuzz for).
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$B/lsan_off.o"

cmake -S mayhem/cmake -B "$B" -DCMAKE_BUILD_TYPE=None \
  -DSCOPEHAL_SRC="$SCOPEHAL_SRC" \
  -DCMAKE_C_FLAGS="$SANITIZER_FLAGS $COV $DEBUG_FLAGS -O1" \
  -DCMAKE_CXX_FLAGS="$SANITIZER_FLAGS $COV $DEBUG_FLAGS -O1" \
  -DCMAKE_EXE_LINKER_FLAGS="$SANITIZER_FLAGS" -DCMAKE_SHARED_LINKER_FLAGS="$SANITIZER_FLAGS" \
  -DFUZZ_ENGINE="$LIB_FUZZING_ENGINE" -DSTANDALONE_MAIN_OBJ="$B/standalone_main.o" -DLSAN_OFF_OBJ="$B/lsan_off.o"
TARGETS="fuzz_csv_import fuzz_vcd_import fuzz_pcapng_import fuzz_trc_import fuzz_wfm_import fuzz_bin_import
 fuzz_wav_import fuzz_touchstone_import fuzz_candump_import fuzz_complex_import fuzz_touchstone_parser
 fuzz_ibis_parser fuzz_eyemask"
tl=()
for t in $TARGETS; do tl+=(--target "$t" --target "$t-standalone"); done
cmake --build "$B" -j"$MAYHEM_JOBS" "${tl[@]}"
for t in $TARGETS; do
  ln -sf "$B/$t" "$SRC/$t"
  ln -sf "$B/$t-standalone" "$SRC/$t-standalone"
done

# Oracle build: the same libraries with normal flags, plus mayhem/test/oracle.cpp.
cmake -S mayhem/cmake -B "$T" -DFUZZ_HARNESSES=OFF -DCMAKE_BUILD_TYPE=Release -DSCOPEHAL_SRC="$SCOPEHAL_SRC" \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build "$T" -j"$MAYHEM_JOBS" --target scopehal_oracle
