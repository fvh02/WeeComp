#!/bin/sh
# Baut den Bausatz (vorgebautes Dolphin für tvOS ohne LTO + Header + Befehle) nach bausatz/.
# Aufruf: werkzeuge/bausatz-bauen.sh <AppleTVOS.sdk> [pgo.profdata]
# LTO=1: eigener Bausatz mit ThinLTO + Profil (nur für Builds mit genau diesem Clang) nach bausatz-lto/
# MCPU=apple-a14: für neuere Chips übersetzen (läuft dann nicht mehr auf älteren Geräten)
# PLATTFORM=ios: Bausatz für iPhone und iPad (iPhoneOS-SDK statt AppleTVOS-SDK) nach bausatz-ios/
# Läuft im Container (docker/Dockerfile.bausatz); vorher werkzeuge/dolphin-holen.sh.
set -e
cd "$(dirname "$0")/.."
SDK="$(cd "$1" && pwd)"; PGO="${2:-}"
[ -n "$PGO" ] && PGO="$(cd "$(dirname "$PGO")" && pwd)/$(basename "$PGO")"
BILD=weecomp-bausatz
PLATTFORM=${PLATTFORM:-tvos}
case $PLATTFORM in
  ios) SDKNAME=iPhoneOS.sdk ;;
  *) SDKNAME=AppleTVOS.sdk ;;
esac
docker image inspect $BILD >/dev/null 2>&1 || docker build -q -t $BILD -f docker/Dockerfile.bausatz docker >/dev/null
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:/arbeit" -v "$SDK:/sdk/$SDKNAME:ro" ${PGO:+-v "$PGO:/pgo.profdata:ro"} \
  -e PGO=${PGO:+/pgo.profdata} -e LTO="${LTO:-}" -e MCPU="${MCPU:-}" -e PLATTFORM=$PLATTFORM -e SDKNAME=$SDKNAME -w /arbeit $BILD sh -c '
set -e
case $PLATTFORM in ios) N=ios-bausatz; Z=arm64-apple-ios17.0 ;; *) N=tvos-bausatz; Z=arm64-apple-tvos17.0 ;; esac
B=build/$N${LTO:+-lto}
if [ ! -f $B/build.ninja ]; then
  cmake -S extern/dolphin -B $B -G Ninja -DCMAKE_TOOLCHAIN_FILE=/arbeit/tvos/$PLATTFORM.cmake -DCMAKE_BUILD_TYPE=Release \
    -DENABLE_QT=OFF -DENABLE_NOGUI=OFF -DENABLE_CLI_TOOL=OFF -DENABLE_TESTS=OFF -DENABLE_AUTOUPDATE=OFF \
    -DENABLE_ANALYTICS=OFF -DUSE_DISCORD_PRESENCE=OFF -DENABLE_VULKAN=OFF -DENABLE_X11=OFF -DENABLE_EGL=OFF \
    -DENABLE_SDL=OFF -DENABLE_EVDEV=OFF -DENABLE_LLVM=OFF -DUSE_UPNP=OFF -DMACOS_CODE_SIGNING=OFF \
    -DUSE_BUNDLED_MOLTENVK=OFF -DUSE_RETRO_ACHIEVEMENTS=OFF -DENABLE_CUBEB=OFF \
    -DWIIRECOMP_GEN_DIR=/arbeit/werkzeuge/gen-stub >/dev/null
  # PGO/LTO erst nach den Compiler-Prüfungen setzen
  P="--target=$Z${MCPU:+ -mcpu=$MCPU}"
  [ -n "$PGO" ] && P="$P -fprofile-use=$PGO -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-profile-instr-missing"
  # Im Profil nicht vorkommender Code wird nicht auf Größe optimiert (kein PGSO) und an kalten Aufrufstellen
  # normal eingebettet: Spielteile, die bei der Aufnahme nicht dran waren, laufen so wie ohne Profil
  [ -n "$PGO" ] && P="$P -mllvm -pgso=false -mllvm -inline-cold-callsite-threshold=225"
  [ -n "$LTO" ] && P="$P -flto=thin"
  cmake $B -DCMAKE_C_FLAGS="$P" -DCMAKE_CXX_FLAGS="$P" -DCMAKE_OBJC_FLAGS="$P" -DCMAKE_OBJCXX_FLAGS="$P" >/dev/null
fi
# Konfiguration auffrischen (neue Quelldateien in CMakeLists.txt)
cmake $B >/dev/null
cd $B
ninja -t commands wiirecomp-tvos | tail -1 > link.txt
ninja $(tr " " "\n" < link.txt | grep -E "\.a$|\.o$" | grep -v gen-stub)
python3 - <<PY
import json
for e in json.load(open("compile_commands.json")):
    if e["file"].endswith("gen-stub/tabelle.cpp"):
        open("gen-cmd.txt","w").write(e["command"])
PY
C=$(sed "s| -o [^ ]* -c [^ ]*\$||" gen-cmd.txt)
eval "$C -MM -MT x /arbeit/werkzeuge/gen-stub/tabelle.cpp" | tr " \\\\" "\n\n" | grep "\.h" | sort -u > deps.txt
cd /arbeit
WR_B=$B WR_SDK=/sdk/$SDKNAME WR_PLATTFORM=$PLATTFORM python3 werkzeuge/bausatz.py $([ $PLATTFORM = ios ] && echo bausatz-ios || echo bausatz)${LTO:+-lto}
'
