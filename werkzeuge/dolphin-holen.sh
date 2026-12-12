#!/bin/sh
# Holt Dolphin in der passenden Version nach extern/dolphin, wendet den WeeComp-Patch an und hängt
# Laufzeit, Generator und tvOS-App ein.
set -e
cd "$(dirname "$0")/.."
B=$(cat dolphin/basis.txt)
[ -d extern/dolphin/.git ] || git clone https://github.com/dolphin-emu/dolphin.git extern/dolphin
cd extern/dolphin
git fetch -q origin
git checkout -q -f "$B"
git clean -q -fd Source
git submodule update -q --init --recursive
git apply ../../dolphin/weecomp.patch
ln -sfn ../../../../../runtime Source/Core/Core/WiiRecomp
ln -sfn ../../../../generator Source/Core/WiiRecompGen
ln -sfn ../../../../tvos/app Source/Core/WiiRecompTvOS
echo "Dolphin $B mit WeeComp-Patch bereit"
