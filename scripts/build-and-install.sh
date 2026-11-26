#!/usr/bin/env bash
# ============================================================================
# CleanFeed — Build & Install (macOS), полный цикл одной командой
# ============================================================================
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

"$SCRIPT_DIR/build.sh" "$@"
"$SCRIPT_DIR/install-macos.sh"