#!/usr/bin/env bash
# ============================================================================
# CleanFeed — Build Script (macOS)
# Собирает VST3 + AU (Apple Audio Component) из одного исходника.
# ============================================================================
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"

RED='\033[0;31m'; GREEN='\033[0;32m'; CYAN='\033[0;36m'; NC='\033[0m'

# --- Найти CMake -----------------------------------------------------------
CMake_BIN="${CMAKE_BIN:-}"
if [ -z "$CMake_BIN" ]; then
    if command -v cmake >/dev/null 2>&1; then
        CMake_BIN="cmake"
    else
        for c in "$HOME/.local/tools"/cmake-*/CMake.app/Contents/bin/cmake; do
            [ -x "$c" ] && CMake_BIN="$c" && break
        done
    fi
fi
if [ -z "$CMake_BIN" ]; then
    echo -e "${RED}CMake не найден.${NC} Установите CMake или задайте CMAKE_BIN=/path/to/cmake"
    exit 1
fi

# --- Найти JUCE ------------------------------------------------------------
JUCE_ROOT="${1:-${JUCE_PATH:-}}"
if [ -z "$JUCE_ROOT" ]; then
    for p in "$HOME/JUCE" "$HOME/juce" /Applications/JUCE; do
        [ -f "$p/CMakeLists.txt" ] && JUCE_ROOT="$p" && break
    done
fi
if [ -z "$JUCE_ROOT" ]; then
    echo -e "${RED}JUCE не найден.${NC} Укажите путь: $0 /path/to/JUCE"
    exit 1
fi

echo -e "${CYAN}▶ CMake:${NC} $CMake_BIN"
echo -e "${CYAN}▶ JUCE: ${NC} $JUCE_ROOT"
echo ""

"$CMake_BIN" -S "$PROJECT_DIR" -B "$PROJECT_DIR/Build" \
    -DJUCE_PATH="$JUCE_ROOT" -DCMAKE_BUILD_TYPE=Release

"$CMake_BIN" --build "$PROJECT_DIR/Build" --config Release -j "$(sysctl -n hw.ncpu)"

ART="$PROJECT_DIR/Build/CleanFeed_artefacts/Release"
echo ""
echo -e "${GREEN}════════ Готово ════════${NC}"
[ -d "$ART/VST3/CleanFeed.vst3" ]      && echo "  VST3: $ART/VST3/CleanFeed.vst3"
[ -d "$ART/AU/CleanFeed.component" ]   && echo "  AU:   $ART/AU/CleanFeed.component"
echo ""
echo "Установка в систему: ./scripts/install-macos.sh"