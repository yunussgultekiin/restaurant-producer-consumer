#!/usr/bin/env bash
set -euo pipefail

readonly ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
readonly BUILD_DIR="$ROOT_DIR/build"
readonly TSAN_BUILD_DIR="$ROOT_DIR/build-tsan"
readonly BINARY="$BUILD_DIR/restaurant"
readonly TSAN_BINARY="$TSAN_BUILD_DIR/restaurant"
readonly COMPILER="${CXX:-clang++}"
readonly SEED=42
readonly STAGE_COUNT=5
readonly STAGE_TITLES=(
    "Balanced flow: 2 waiters, 3 chefs, 5-slot buffer"
    "Rush hour: buffer fills up, waiters block on the emptySlots semaphore"
    "Quiet hour: buffer drains, chefs block on the fullSlots semaphore"
    "Mutex removed: race condition, lost orders and empty slot reads"
    "ThreadSanitizer: no race in safe mode, data races in unsafe mode"
)

usage() {
    cat <<EOF
Usage: ./demo.sh [command]

Presentation demo of the restaurant Producer–Consumer simulation.

Commands:
  all          Run all 5 stages in order, waiting for Enter between stages (default).
  stage <n>    Run only stage n (1-$STAGE_COUNT).
  list         List the stages.
  build        Rebuild the normal and ThreadSanitizer binaries.
  help         Show this help.

The compiler can be changed with CXX (default clang++): CXX=g++ ./demo.sh build
EOF
}

fail() {
    echo "error: $*" >&2
    exit 1
}

build_variant() {
    local build_dir="$1"
    shift
    cmake -S "$ROOT_DIR" -B "$build_dir" -DCMAKE_CXX_COMPILER="$COMPILER" "$@" >/dev/null
    cmake --build "$build_dir" --parallel >/dev/null
}

command_build() {
    echo "Building ($COMPILER)..."
    build_variant "$BUILD_DIR"
    build_variant "$TSAN_BUILD_DIR" -DENABLE_TSAN=ON
    echo "Ready: $BINARY and $TSAN_BINARY"
}

ensure_built() {
    [[ -x "$BINARY" && -x "$TSAN_BINARY" ]] || command_build
}

print_stage_header() {
    local stage="$1"
    echo
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
    echo "  STAGE $stage/$STAGE_COUNT · ${STAGE_TITLES[stage - 1]}"
    echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
}

run_restaurant() {
    echo "\$ ./restaurant $*"
    echo
    local status=0
    "$BINARY" "$@" || status=$?
    echo
    echo "Exit code: $status"
}

run_tsan() {
    local output
    output="$("$TSAN_BINARY" "$@" 2>&1 >/dev/null || true)"
    if grep -q "unexpected memory mapping" <<<"$output"; then
        output="$(setarch "$(uname -m)" -R "$TSAN_BINARY" "$@" 2>&1 >/dev/null || true)"
    fi
    printf '%s' "$output"
}

report_tsan() {
    local mode="$1"
    local arguments=(--orders 4 --scenario rush --seed "$SEED" --mode "$mode")
    echo "\$ ./build-tsan/restaurant ${arguments[*]}"
    local output
    output="$(run_tsan "${arguments[@]}")"
    local race_count
    race_count="$(grep -c "WARNING: ThreadSanitizer: data race" <<<"$output" || true)"
    echo "  ThreadSanitizer warnings: $race_count"
    grep "SUMMARY: ThreadSanitizer" <<<"$output" | grep -oE "src/[^ ]+ in [A-Za-z_]+::[A-Za-z_]+" | sort -u | sed 's/^/    /' || true
    echo
}

stage_1() {
    run_restaurant --scenario balanced --orders 6 --seed "$SEED"
}

stage_2() {
    run_restaurant --scenario rush --orders 8 --seed "$SEED"
}

stage_3() {
    run_restaurant --scenario quiet --orders 4 --seed "$SEED"
}

stage_4() {
    run_restaurant --scenario rush --orders 8 --seed "$SEED" --mode unsafe
}

stage_5() {
    report_tsan safe
    report_tsan unsafe
}

run_stage() {
    local stage="$1"
    [[ "$stage" =~ ^[1-9][0-9]*$ ]] && ((stage <= STAGE_COUNT)) || fail "stage must be between 1 and $STAGE_COUNT: '$stage'"
    print_stage_header "$stage"
    "stage_$stage"
}

wait_for_next_stage() {
    local stage="$1"
    ((stage < STAGE_COUNT)) || return 0
    [[ -t 0 ]] || return 0
    read -r -p "Press Enter for stage $((stage + 1))/$STAGE_COUNT..."
}

command_all() {
    ensure_built
    local stage
    for ((stage = 1; stage <= STAGE_COUNT; stage++)); do
        run_stage "$stage"
        wait_for_next_stage "$stage"
    done
    echo "Demo finished."
}

command_stage() {
    [[ $# -eq 1 ]] || fail "stage expects a single stage number, e.g. ./demo.sh stage 2"
    ensure_built
    run_stage "$1"
}

command_list() {
    local stage
    for ((stage = 1; stage <= STAGE_COUNT; stage++)); do
        echo "  $stage. ${STAGE_TITLES[stage - 1]}"
    done
}

main() {
    local command="${1:-all}"
    [[ $# -gt 0 ]] && shift
    case "$command" in
        help | -h | --help) usage; return ;;
        all | stage | list | build) ;;
        *) usage >&2; fail "unknown command '$command'" ;;
    esac
    command -v cmake >/dev/null 2>&1 || fail "cmake is not installed or not on PATH"
    command -v "$COMPILER" >/dev/null 2>&1 || fail "$COMPILER is not installed or not on PATH"
    "command_$command" "$@"
}

main "$@"
