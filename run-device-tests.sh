#!/bin/bash

# Usage: run-device-tests.sh [--build] [--no-jumpers] [harness options...]
#   --build       compile the test firmware first
#   --no-jumpers  skip the tests that need jumper wires between the I2S pins
# Other options, such as --usb and --timeout, are passed to the test harness.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
HARNESS="$SCRIPT_DIR/lib/on-device-testing/pico/run-tests.sh"

BUILD=false
JUMPERS=true
HARNESS_OPTIONS=()

while [ $# -gt 0 ]; do
    case "$1" in
        --build)
            BUILD=true
            ;;
        --no-jumpers)
            JUMPERS=false
            ;;
        -h|--help)
            echo "Usage: run-device-tests.sh [--build] [--no-jumpers] [harness options...]"
            echo "  --build       compile the test firmware first"
            echo "  --no-jumpers  skip the tests that need jumper wires between the I2S pins"
            echo ""
            echo "The test harness accepts these options:"
            "$HARNESS" --help
            exit 0
            ;;
        *)
            HARNESS_OPTIONS+=("$1")
            ;;
    esac
    shift
done

if [ ! -x "$HARNESS" ]; then
    echo "The test harness is missing: $HARNESS" >&2
    echo "Initialize the submodules with: git submodule update --init --recursive" >&2
    exit 1
fi

if [ "$BUILD" = true ]; then
    "$SCRIPT_DIR/compile.sh"
fi

PROGRAMS=(pio-i2s-tests)
if [ "$JUMPERS" = true ]; then
    PROGRAMS+=(pio-i2s-jumper-tests)
fi

for PROGRAM in "${PROGRAMS[@]}"; do
    if [ ! -f "$SCRIPT_DIR/build/$PROGRAM.elf" ]; then
        echo "Firmware not found: $SCRIPT_DIR/build/$PROGRAM.elf" >&2
        echo "Run with --build to compile it first." >&2
        exit 1
    fi
done

FAILED=""
for PROGRAM in "${PROGRAMS[@]}"; do
    echo "== $PROGRAM"
    "$HARNESS" ${HARNESS_OPTIONS[@]+"${HARNESS_OPTIONS[@]}"} "$SCRIPT_DIR/build/$PROGRAM.elf" ||
        FAILED="$FAILED $PROGRAM"
done

if [ -n "$FAILED" ]; then
    echo "These test programs failed:$FAILED" >&2
    exit 1
fi
