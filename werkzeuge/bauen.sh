#!/bin/sh
# Baut WeeComp für Windows und Linux nach dist/ (Generator, Oberfläche, Bausatz).
# Aufruf: werkzeuge/bauen.sh [version]   Voraussetzung: extern/dolphin (werkzeuge/dolphin-holen.sh)
# und bausatz/ (werkzeuge/bausatz-bauen.sh).
set -e
cd "$(dirname "$0")/.."
V="${1:-$(date +%Y.%m.%d)}"
[ -f bausatz/bausatz.json ] || { echo "bausatz/ fehlt: werkzeuge/bausatz-bauen.sh <AppleTVOS.sdk>"; exit 1; }
BILD=weecomp-bausatz
docker image inspect $BILD >/dev/null 2>&1 || docker build -q -t $BILD -f docker/Dockerfile.bausatz docker >/dev/null
mkdir -p .cache/go
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e GOPATH=/arbeit/.cache/go -e GOMODCACHE=/arbeit/.cache/go/mod \
  -e GOFLAGS=-mod=mod -e V="$V" -v "$PWD:/arbeit" -w /arbeit $BILD sh -c '
set -e
sh gen/bauen.sh
mkdir -p aus/windows aus/linux
go run ./werkzeuge/icon aus/WeeComp.ico aus/WeeComp.png
go run github.com/akavel/rsrc@v0.10.2 -arch amd64 -ico aus/WeeComp.ico -manifest werkzeuge/WeeComp.manifest -o rsrc_windows_amd64.syso
CGO_ENABLED=0 GOOS=windows GOARCH=amd64 go build -trimpath -ldflags "-s -w -H windowsgui -X main.version=$V" -o aus/windows/WeeComp.exe .
CGO_ENABLED=0 GOOS=windows GOARCH=amd64 go build -trimpath -ldflags "-s -w" -o aus/windows/dolphinbar-bridge.exe ./werkzeuge/dolphinbar-bridge
CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags "-s -w" -o aus/linux/dolphinbar-bridge ./werkzeuge/dolphinbar-bridge
# webview_go erwartet webkit2gtk-4.0; 4.1 ist API-gleich
mkdir -p /tmp/pc && sed "s/^Name:.*/Name: webkit2gtk-4.0/" /usr/lib/pkgconfig/webkit2gtk-4.1.pc > /tmp/pc/webkit2gtk-4.0.pc
PKG_CONFIG_PATH=/tmp/pc CGO_ENABLED=1 go build -trimpath -ldflags "-s -w -X main.version=$V" -o aus/linux/weecomp . 2>&1 | grep -v warning || true
'
for p in linux windows; do
  rm -rf dist/$p; mkdir -p dist/$p
  cp -r bausatz dist/$p/
  # LTO-Bausatz und PGO-Profile für die Seeds (profile/ ist nicht im Git, siehe README, PGO profile)
  [ -f bausatz-lto/bausatz.json ] && cp -r bausatz-lto dist/$p/
  for k in bausatz-ios bausatz-ios-lto; do [ -f $k/bausatz.json ] && cp -r $k dist/$p/; done
  [ -d profile ] && mkdir -p dist/$p/profile && cp profile/*.profdata dist/$p/profile/
  cp LICENSE THIRD_PARTY.md dist/$p/
done
cp aus/linux/weecomp gen/aus/linux/weecomp-gen aus/WeeComp.png werkzeuge/weecomp.desktop werkzeuge/installieren-linux.sh dist/linux/
cp aus/linux/dolphinbar-bridge werkzeuge/dolphinbar-bridge/99-dolphinbar.rules dist/linux/
cp aus/windows/WeeComp.exe gen/aus/windows/weecomp-gen.exe aus/windows/dolphinbar-bridge.exe dist/windows/
(cd dist && rm -f WeeComp-linux.tar.gz WeeComp-windows.zip && tar czf WeeComp-linux.tar.gz -C linux . && cd windows && python3 -c "import shutil; shutil.make_archive('../WeeComp-windows','zip','.')")
ls -la dist
