#!/usr/bin/env bash
#
# mayhem/build.sh — build this repo's fuzz harness(es). EDIT per repo.
#
# Runs inside the commit image (mayhem/Dockerfile) as `mayhem` in /mayhem. The base image
# (ghcr.io/savantenvs/base) already exports the build contract — use these, don't redefine:
#   CC, CXX             stock clang / clang++
#   LIB_FUZZING_ENGINE  -fsanitize=fuzzer   (link into each harness that has a LLVMFuzzer entry)
#   SANITIZER_FLAGS     -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
#                       (ASan + UBSan, both set to HALT — so Mayhem catches memory AND UB defects)
#   DEBUG_FLAGS         -g -gdwarf-3   (DWARF debug info — always on for fuzz/standalone builds,
#                       independent of the sanitizer off-switch; DWARF version must be < 4)
#   RUST_DEBUG_FLAGS    -C debuginfo=2 -C force-frame-pointers=yes -C llvm-args=-gdwarf-3
#                       (thread through RUSTFLAGS on every cargo-fuzz build)
#   GO_DEBUG_FLAGS      -gcflags=all=-N -l
#                       (thread through go build / go-fuzz-build so the linked ELF keeps symbols)
#   SRC                 /mayhem (the repo source)
#
# Contract: build EVERYTHING here — one runnable binary per fuzz harness, AND the project's test
# suite (so mayhem/test.sh only has to RUN it, never compile). Keep it ADDITIVE (build upstream as
# upstream documents; don't edit upstream files). IMPORTANT: build the PROJECT ITSELF with
# $SANITIZER_FLAGS and $DEBUG_FLAGS (not just the harness) so the fuzzed code is instrumented
# AND carries DWARF < 4 symbols — otherwise ASan/UBSan only see the harness, not the library
# you're trying to find bugs in, and backtraces won't resolve project source lines. Build the TEST
# suite with the project's NORMAL flags (a clean, independent build) so test.sh stays an honest
# functional oracle and won't false-fail on benign UB. Leave the test binary/runner where test.sh
# expects it.
set -euo pipefail

# clang rejects SOURCE_DATE_EPOCH='' (empty) — it must be unset or a valid integer.
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

# Build knobs come from the ENVIRONMENT (overridable), with sane defaults — no if-statements,
# just parameter-expansion fallbacks. Default sanitizers are the base's ASan+UBSan (halting); override
# per build via the Dockerfile's `--build-arg SANITIZER_FLAGS="..."`.
# NB: SANITIZER_FLAGS uses `=` (no colon) on purpose — `=` only fills when the var is UNSET, so an
# explicit EMPTY value (`--build-arg SANITIZER_FLAGS=`) is honored and builds with NO sanitizers
# (useful when you want the program's natural crash / full backtrace, not an ASan report). The other
# knobs use `:=` (default on empty too). MAYHEM_JOBS sets build parallelism (falls back to nproc).
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
# DEBUG_FLAGS carries DWARF debug info INDEPENDENTLY of the sanitizer off-switch (so an empty
# SANITIZER_FLAGS still yields DWARF symbols). DWARF MUST be < 4 (Mayhem triage can't read >=4); clang-19's
# plain `-g` emits DWARF-5, so `-gdwarf-3` is explicit. Apply $DEBUG_FLAGS to the fuzz/harness/standalone
# builds (NOT the test/oracle build). Rust/Go carry the same intent via their language flags below.
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${RUST_DEBUG_FLAGS:=-C debuginfo=2 -C force-frame-pointers=yes -C llvm-args=-gdwarf-3}"
: "${GO_DEBUG_FLAGS:=-gcflags=all=-N -l}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
# COVERAGE_FLAGS: empty by default → no effect on the normal oracle build. Set it via the Dockerfile's
# `--build-arg COVERAGE_FLAGS="-fprofile-instr-generate -fcoverage-mapping"` to instrument the TEST
# build for source-coverage measurement (how much of the project the test suite actually exercises —
# a quality signal for the oracle; complements the anti-reward-hack sabotage check). APPEND it to the
# test build's compile+link flags in step 3 (NOT the fuzz build); after `test.sh` runs, merge with
# `llvm-profdata` and report with `llvm-cov`. Empty value is honored (`=`, not `:=`).
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS RUST_DEBUG_FLAGS GO_DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"

# pslab-firmware is bare-metal PIC24 firmware (XC16 + CMake); its own build cannot produce a host
# binary. The fuzzed code (the SD-card command handlers and the vendored FatFs) is plain C, so it is
# compiled for the host here, against a small stand-in for XC16's <xc.h> (mayhem/harnesses/shim) and
# host mocks of the hardware it talks to (UART1, the SD card's SPI sector I/O, the RTC:
# mayhem/harnesses/hw_stubs.c). Outputs go to build-mayhem/ (gitignored by upstream's `build*`).
OUT="$SRC/build-mayhem"
mkdir -p "$OUT/fuzz" "$OUT/test"

INCLUDES=(-I"$SRC/mayhem/harnesses/shim" -I"$SRC/mayhem/harnesses" -I"$SRC/src")
# The firmware sources exercised by the SD-card commands (cmd_table[14]).
PROJECT_SRCS=(
  src/sdcard/sdcard.c
  src/sdcard/fatfs/ff.c
  src/sdcard/fatfs/ffunicode.c
  src/sdcard/fatfs/ffsystem.c
  src/sdcard/fatfs/diskio.c
)
SUPPORT_SRCS=(mayhem/harnesses/hw_stubs.c mayhem/harnesses/sdcard_board.c)

# compile <outdir> <flags...> -- <sources...>  -> objects in <outdir>
compile() {
  local dir="$1"; shift
  local flags=()
  while [ "$1" != "--" ]; do flags+=("$1"); shift; done
  shift
  local s
  for s in "$@"; do
    $CC "${flags[@]}" "${INCLUDES[@]}" -c "$s" -o "$dir/$(basename "${s%.c}").o"
  done
}

# 1) The project + mocks, sanitized and instrumented with DWARF 3, then the harness twice.
# shellcheck disable=SC2086
compile "$OUT/fuzz" $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link -O1 -- \
  "${PROJECT_SRCS[@]}" "${SUPPORT_SRCS[@]}"
# shellcheck disable=SC2086
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.c" -o "$OUT/fuzz/lsan_off.o"
FUZZ_OBJS=("$OUT"/fuzz/{sdcard,ff,ffunicode,ffsystem,diskio,hw_stubs,sdcard_board,lsan_off}.o)
# shellcheck disable=SC2086
$CC $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "${INCLUDES[@]}" \
  "$SRC/mayhem/harnesses/fuzz_sdcard.c" "${FUZZ_OBJS[@]}" -o "$OUT/fuzz_sdcard"
# shellcheck disable=SC2086
$CC $SANITIZER_FLAGS $DEBUG_FLAGS "${INCLUDES[@]}" "$STANDALONE_FUZZ_MAIN" \
  "$SRC/mayhem/harnesses/fuzz_sdcard.c" "${FUZZ_OBJS[@]}" -o "$OUT/fuzz_sdcard-standalone"

# 2) fuzz_dispatch: the whole firmware behind the UART1 command dispatcher, as an AFL file-input
#    target (fresh process per input: the firmware keeps its state in globals). Every firmware source
#    except the ones that cannot run on a host: main.c (init + endless state loop), boot/*.S (PIC24
#    assembly), sd_spi.c (SPI bit protocol; the card is the hw_stubs RAM disk, empty here), uart.c
#    (register-level UART driver; modelled in hw_stubs.c), fatfs_demo.c (demo, never called).
#    XC16-isms are mapped on the command line: ISR/section attributes to `unused`, enums to 16-bit
#    like XC16 (-fshort-enums), and dispatch_shim/xc.h holds the SFRs and builtins.
DOUT="$OUT/dispatch"
mkdir -p "$DOUT"
DISPATCH_INCLUDES=(-I"$SRC/mayhem/harnesses/dispatch_shim" -I"$SRC/mayhem/harnesses" -I"$SRC/src")
DISPATCH_DEFS=(-D__interrupt__=unused -Dinterrupt=unused -Dno_auto_psv=unused -Dfar=unused
               "-Dsfr(x)=unused" -fshort-enums)
mapfile -t DISPATCH_SRCS < <(cd "$SRC" && find src -name '*.c' \
  ! -path 'src/main.c' ! -path 'src/bus/uart/uart.c' ! -path 'src/sdcard/sd_spi.c' \
  ! -path 'src/sdcard/fatfs/fatfs_demo.c' | LC_ALL=C sort)
DISPATCH_SRCS+=(mayhem/harnesses/hw_stubs.c mayhem/harnesses/dispatch_masked.c
                mayhem/harnesses/dispatch_shim/sfr_gen.c mayhem/harnesses/fuzz_dispatch.c)
# build_dispatch <outdir> <output binary> <compiler> <flags...> [-- <extra link objects...>]
build_dispatch() {
  local dir="$1" bin="$2"; shift 2
  local cc_flags=() extra=() s o
  while [ $# -gt 0 ] && [ "$1" != "--" ]; do cc_flags+=("$1"); shift; done
  [ $# -gt 0 ] && { shift; extra=("$@"); }
  local objs=()
  mkdir -p "$dir"
  for s in "${DISPATCH_SRCS[@]}"; do
    o="$dir/$(echo "${s%.c}" | tr / _).o"
    if grep -q '__asm__' "$SRC/$s"; then
      # PIC24 inline assembly (`repeat #n` delay loops, `reset`): emit the assembly without the
      # integrated assembler, drop the #APP..#NO_APP blocks, assemble the rest for the host.
      "${cc_flags[@]}" "${DISPATCH_DEFS[@]}" "${DISPATCH_INCLUDES[@]}" -fno-integrated-as -S "$SRC/$s" -o "${o%.o}.s"
      sed '/^[[:space:]]*#APP/,/^[[:space:]]*#NO_APP/d' "${o%.o}.s" > "${o%.o}.host.s"
      "${cc_flags[@]}" -c "${o%.o}.host.s" -o "$o"
    else
      "${cc_flags[@]}" "${DISPATCH_DEFS[@]}" "${DISPATCH_INCLUDES[@]}" -c "$SRC/$s" -o "$o"
    fi
    objs+=("$o")
  done
  "${cc_flags[@]}" "${objs[@]}" "${extra[@]}" -o "$bin"
}
# shellcheck disable=SC2086
build_dispatch "$DOUT" "$OUT/fuzz_dispatch" afl-clang-fast $SANITIZER_FLAGS $DEBUG_FLAGS -O1 -- "$OUT/fuzz/lsan_off.o"

# 3) The known-answer suite, with normal flags (no sanitizers), for mayhem/test.sh.
# shellcheck disable=SC2086
compile "$OUT/test" -O1 $COVERAGE_FLAGS -- "${PROJECT_SRCS[@]}" "${SUPPORT_SRCS[@]}"
# shellcheck disable=SC2086
$CC -O1 $COVERAGE_FLAGS "${INCLUDES[@]}" "$SRC/mayhem/selftest/sdcard_selftest.c" \
  "$OUT"/test/{sdcard,ff,ffunicode,ffsystem,diskio,hw_stubs,sdcard_board}.o -o "$OUT/sdcard_selftest"
# The dispatcher with normal flags: test.sh feeds it known command streams.
# shellcheck disable=SC2086
build_dispatch "$OUT/test/dispatch" "$OUT/dispatch_host" "$CC" -O1 $COVERAGE_FLAGS

echo "built: $OUT/fuzz_sdcard $OUT/fuzz_sdcard-standalone $OUT/fuzz_dispatch $OUT/sdcard_selftest $OUT/dispatch_host"
