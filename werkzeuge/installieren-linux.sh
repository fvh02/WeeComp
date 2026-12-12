#!/bin/sh
# WeeComp ins Anwendungsmenü eintragen (Programm bleibt in diesem Ordner)
set -e
D="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$HOME/.local/share/applications" "$HOME/.local/share/icons/hicolor/256x256/apps"
cp "$D/WeeComp.png" "$HOME/.local/share/icons/hicolor/256x256/apps/weecomp.png"
sed "s|^Exec=.*|Exec=\"$D/weecomp\"|" "$D/weecomp.desktop" > "$HOME/.local/share/applications/weecomp.desktop"
