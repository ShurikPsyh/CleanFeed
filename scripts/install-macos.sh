#!/usr/bin/env bash
# ============================================================================
# CleanFeed — macOS Installer
# Копирует собранные CleanFeed.vst3 и CleanFeed.component в системные папки.
# AU обновляется через ditto: папка Components принадлежит root, и rm -rf там
# требует sudo; ditto обновляет существующий бандл на месте.
# ============================================================================
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
ART="${CLEANFEED_ART:-${PROJECT_DIR}/Build/CleanFeed_artefacts/Release}"

RED='\033[0;31m'; GREEN='\033[0;32m'; CYAN='\033[0;36m'; YELLOW='\033[1;33m'; NC='\033[0m'

VST3_SRC="$ART/VST3/CleanFeed.vst3"
AU_SRC="$ART/AU/CleanFeed.component"
VST3_DST="/Library/Audio/Plug-Ins/VST3/CleanFeed.vst3"
AU_DST="/Library/Audio/Plug-Ins/Components/CleanFeed.component"

echo ""
echo "╔═══════════════════════════════════════════════╗"
echo "║        CleanFeed — macOS Installer           ║"
echo "╚═══════════════════════════════════════════════╝"
echo ""

if [ ! -d "$VST3_SRC" ] && [ ! -d "$AU_SRC" ]; then
    echo -e "${RED}✖ Сборка не найдена:${NC} $ART"
    echo "  Сначала выполните: ./scripts/build.sh"
    exit 1
fi

install_bundle() {
    local src="$1" dst="$2" label="$3"
    [ -d "$src" ] || { echo -e "${YELLOW}⚠ ${label}: не найден, пропуск${NC}"; return 0; }
    echo -e "${CYAN}▶ Установка ${label}...${NC}"
    if ! ditto "$src" "$dst" 2>/dev/null; then
        sudo ditto "$src" "$dst"
    fi
    echo -e "${GREEN}  ✓ ${dst}${NC}"
}

install_bundle "$VST3_SRC" "$VST3_DST" "VST3"
install_bundle "$AU_SRC"   "$AU_DST"   "AU (Audio Component)"

# Обновляем кэш AudioComponent, чтобы Logic/GarageBand сразу увидели AU
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo ""
echo -e "${CYAN}▶ Проверка...${NC}"
OK=0
[ -f "$VST3_DST/Contents/MacOS/CleanFeed" ] && echo -e "  ${GREEN}✓ VST3 установлен${NC}" && OK=1
[ -f "$AU_DST/Contents/MacOS/CleanFeed" ]   && echo -e "  ${GREEN}✓ AU установлен${NC}"   && OK=1

if [ "$OK" -eq 1 ]; then
    echo ""
    echo -e "${GREEN}Готово! Перезапустите DAW и ищите CleanFeed в FX → Restoration.${NC}"
    echo "Проверка AU: auval -v aufx ClnF Shrk"
else
    echo -e "${RED}✖ Ничего не установлено.${NC}"
    exit 1
fi
