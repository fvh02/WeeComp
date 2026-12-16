#!/usr/bin/env python3
"""seed-messung.py <games/Seite.md> <version> <seed> <apple tv> <server>
Trägt eine Seed-Messung in die Spieleseite ein (Zeile mit gleichem Seed wird ersetzt)."""
import sys
seite, version, seed, tv, server = sys.argv[1:6]
KOPF = ["## Seed measurements", "",
        "Server: Linux x86-64, dual core, unlimited speed.", "",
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
    return [int(x) if x.isdigit() else 0 for x in v.split(".")]
zeilen.sort(key=schluessel, reverse=True)
z[j:ende] = zeilen
open(seite, "w").write("\n".join(z) + "\n")
