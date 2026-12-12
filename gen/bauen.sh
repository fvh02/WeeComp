#!/bin/sh
# Baut weecomp-gen für Linux (x86_64) und Windows (x86_64, MinGW). Läuft im Container (docker/Dockerfile.bausatz),
# Arbeitsordner = Repository; Dolphin-Quellen aus extern/dolphin (werkzeuge/dolphin-holen.sh).
set -e
D=/arbeit/extern/dolphin
SRC="/arbeit/generator/wiirecomp-gen.cpp /arbeit/generator/Emit.cpp /arbeit/generator/Native.cpp $D/Source/Core/Common/GekkoDisassembler.cpp $D/Source/Core/Core/PowerPC/PPCTables.cpp /arbeit/gen/shim.cpp"
FL="-std=c++23 -O2 -DFMT_HEADER_ONLY -I/arbeit/gen/stub -I$D/Source/Core -I$D/Externals/fmt/fmt/include -DWIIRECOMP_INLINE_NAMEN=weecomp_namen() -include string"
FL="$FL -Dweecomp_namen=weecomp_namen_fn"
mkdir -p /arbeit/gen/aus/linux /arbeit/gen/aus/windows
echo "std::string weecomp_namen_fn();" > /tmp/vor.h
clang++ $FL -include /tmp/vor.h $SRC -static -o /arbeit/gen/aus/linux/weecomp-gen
x86_64-w64-mingw32-g++ $FL -include /tmp/vor.h $SRC -static -o /arbeit/gen/aus/windows/weecomp-gen.exe
