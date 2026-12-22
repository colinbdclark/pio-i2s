#!/bin/bash

# Usage: ./run-all-tests.sh [run-device-tests.sh options...]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

echo "========================================"
echo "  Checking the generated PIO headers"
echo "========================================"
"$SCRIPT_DIR/update-pio-header.sh" --check
echo "The PIO headers in $(basename "$SCRIPT_DIR")/include are up to date."

echo ""
echo "========================================"
echo "  Host tests"
echo "========================================"
"$SCRIPT_DIR/run-host-tests.sh"

echo ""
echo "========================================"
echo "  Device tests"
echo "========================================"
"$SCRIPT_DIR/run-device-tests.sh" --build "$@"
