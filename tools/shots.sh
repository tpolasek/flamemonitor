#!/bin/sh
# Configure, build, then render every dashboard state to shots/*.png so the UI
# can be reviewed (or auto-checked) without running the window.
set -e
cd "$(dirname "$0")/.."

cmake -S . -B build
cmake --build build

./build/firemonitor --shots-all "${1:-shots}"
