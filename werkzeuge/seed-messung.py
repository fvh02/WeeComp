#!/usr/bin/env python3
"""seed-messung.py <games/Seite.md> <version> <seed> <apple tv> <server>
Trägt eine Seed-Messung in die Spieleseite ein (Zeile mit gleichem Seed wird ersetzt)."""
import sys
seite, version, seed, tv, server = sys.argv[1:6]
KOPF = ["## Seed measurements", "",
        "Server: Linux x86-64, dual core, unlimited speed.", "",
        "Measured in speed, not FPS: when the emulation can't keep up, the whole Wii runs slower and the game goes into slow motion. Speed is emulated time divided by real time, 100 % is as fast as on a Wii, and it is comparable between games that render at 60, 30 or a changing frame rate. The speed limit is off during these tests only (the app keeps it on), so values above 100 % show the headroom.", "",
        "| Version | Seed | Apple TV | Server |", "|---|---|---|---|"]
zeile = f"| {version} | [`{seed}`](../seeds/{seed}.json) | {tv} | {server} |"
z = open(seite).read().rstrip("\n").split("\n")
if KOPF[0] not in z:
    z += [""] + KOPF
i = z.index(KOPF[0])
j = next(n for n in range(i, len(z)) if z[n].startswith("|---")) + 1
ende = j
while ende < len(z) and z[ende].startswith("|"):
    ende += 1
zeilen = [l for l in z[j:ende] if f"`{seed}`" not in l] + [zeile]
def schluessel(l):
    v = l.split("|")[1].strip()
    if not all(x.isdigit() for x in v.split(".")):
        return [999]  # benannte Zweige (gx-alpha-1.0.0 …) oben, in Eintragsreihenfolge
    return [int(x) for x in v.split(".")]
zeilen.sort(key=schluessel, reverse=True)
z[j:ende] = zeilen
open(seite, "w").write("\n".join(z) + "\n")
