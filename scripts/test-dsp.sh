#!/usr/bin/env bash
# ============================================================================
# CleanFeed — verify the feedback-suppression DSP offline.
#
# Simulates an acoustic loop (mic -> amp -> speaker -> room -> mic) and checks
# that the suppressor keeps it stable for several scenarios. 3.9.28 removed the
# Studio profile, so there is a single (live) run.
# ============================================================================
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"

OUT="${TMPDIR:-/tmp}/cleanfeed_dsp_test"
clang++ -std=c++17 -O2 -Wall -Wextra \
    "$PROJECT_DIR/tests/feedback_test.cpp" -o "$OUT"

"$OUT"
