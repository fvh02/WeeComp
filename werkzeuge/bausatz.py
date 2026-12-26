#!/usr/bin/env python3
"""Stellt den Bausatz zusammen (vorgebautes Dolphin für tvOS + Header + Befehle).

bausatz.py <ausgabe-ordner>   (im Container, Arbeitsordner = Repository)
Quelle: build/tvos-bausatz (link.txt, gen-cmd.txt, deps.txt aus werkzeuge/bausatz-bauen.sh)
"""
import hashlib, json, os, pathlib, shutil, sys, re

R = pathlib.Path(__file__).resolve().parent.parent
B = R / os.environ.get("WR_B", "build/tvos-bausatz")
LTO = "lto" in B.name  # privater Bausatz: Profil und LTO bleiben in den Befehlen
D = R / "extern/dolphin"
SDK = os.environ.get("WR_SDK", "/sdk/AppleTVOS.sdk")
PLATTFORM = os.environ.get("WR_PLATTFORM", "tvos")
aus = pathlib.Path(sys.argv[1]).resolve()
if aus.exists():
    shutil.rmtree(aus)
(aus / "lib").mkdir(parents=True)
(aus / "include").mkdir()

link = (B / "link.txt").read_text().split()
start = next(i for i, a in enumerate(link) if a.endswith("clang++"))
link = link[start + 1:]
if "&&" in link:
    link = link[:link.index("&&")]

eingaben, argumente = [], []
skip = False
for a in link:
    if skip:
        skip = False
        continue
    if a == "-o":
        skip = True
        continue
    if not LTO and (a.startswith("-fprofile-use") or a.startswith("-Wno-profile")):
        continue
    if a.endswith(".a") or a.endswith(".o"):
        if "gen-stub" in a:
            continue
        ziel = aus / "lib" / a.replace("/", "_")
        shutil.copy2(B / a, ziel)
        eingaben.append("{KIT}/lib/" + ziel.name)
        continue
    argumente.append(a.replace(SDK, "{SDK}"))
# WeeComp ruft den Linker als „clang“ auf (nicht clang++): C++-Laufzeit ausdrücklich dazunehmen
argumente.append("-lc++")
# LTO-Bausatz: Codegen-Cache, damit ein Neulinken nur geänderte Teile neu optimiert
if LTO:
    argumente.append("-Wl,-cache_path_lto,{CACHE}")
# Profil-Pfad als Platzhalter: WeeComp setzt das Profil aus dem Seed ein
PGO_PFAD = "/pgo.profdata"
argumente = [a.replace(PGO_PFAD, "{PROFIL}") for a in argumente]

# Header für den erzeugten Code (Wurzeln wie im Compiler-Aufruf, Symlinks nicht auflösen)
wurzeln = [D / "Source/Core", D / "Externals/fmt/fmt/include"]
for zeile in (B / "deps.txt").read_text().split():
    p = pathlib.Path(zeile.replace("/arbeit", str(R)))
    for w in wurzeln:
        try:
            rel = p.relative_to(w)
        except ValueError:
            continue
        (aus / "include" / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(p, aus / "include" / rel)
        break
    else:
        raise SystemExit(f"Header ohne Wurzel: {p}")

cmd = (B / "gen-cmd.txt").read_text().split()
flags = []
for a in cmd[1:]:
    if a in ("-o", "-c") or a.startswith("-I") or (not LTO and (a.startswith("-fprofile-use") or a.startswith("-Wno-profile"))) \
       or a.startswith("-fdiagnostics-color") or a.startswith("-W") or a == "-fobjc-arc" or a.startswith("--system-header"):
        continue
    if a.endswith(".o") or a.endswith(".cpp"):
        continue
    flags.append(a.replace(SDK, "{SDK}").replace('\\"', '"'))
flags = [f for f in flags if not re.fullmatch(r"-O\d", f) and f != "-w"] + ["-O2", "-w", "-I{KIT}/include"]
flags = [f.replace(PGO_PFAD, "{PROFIL}") for f in flags]

shutil.copytree(D / "Data/Sys", aus / "Sys",
                ignore=shutil.ignore_patterns("Themes", "Resources/Flags*", "wiitdb-*.txt"))
# Tasten-Icons für Touch-Steuerung und Tastenbelegung (Narehop, siehe THIRD_PARTY.md)
shutil.copytree(R / "tvos/app/touch", aus / "Sys/Touch")
shutil.copy2(R / "runtime/InterpInline.namen", aus / "InterpInline.namen")
shutil.copy2(R / ("tvos/app/Info-ios.plist" if PLATTFORM == "ios" else "tvos/app/Info.plist"), aus / "Info.plist")
shutil.copy2(R / "werkzeuge/vorlage.car", aus / "vorlage.car")
# Kennung: Hash über Befehle und alle Bibliotheken (ein Seed nennt den Bausatz, mit dem er gebaut wurde)
h = hashlib.sha256(json.dumps([flags, argumente, eingaben]).encode())
for f in sorted((aus / "lib").iterdir()):
    h.update(f.name.encode())
    with open(f, "rb") as d:
        for stueck in iter(lambda: d.read(1 << 20), b""):
            h.update(stueck)
art = "lto" if LTO else "normal"
(aus / "bausatz.json").write_text(json.dumps({
    "version": 1, "art": art, "id": f"{art}-{h.hexdigest()[:12]}" if PLATTFORM == "tvos" else f"{PLATTFORM}-{art}-{h.hexdigest()[:12]}",
    "plattform": PLATTFORM, "lto": LTO,
    "compile": flags, "link": argumente, "eingaben": eingaben}, indent=1, ensure_ascii=False))
groesse = sum(f.stat().st_size for f in aus.rglob("*") if f.is_file())
print(f"Bausatz: {aus}  {groesse >> 20} MB, {len(eingaben)} Bibliotheken")
