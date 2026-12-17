#!/usr/bin/env python3
"""gx-formate.py <aufzeichnung.txt> <gx_formate.cpp>: vorab übersetzte Eckpunkt-Lader (gx-alpha) erzeugen.

Die Aufzeichnung kommt von Dolphin mit WIIRECOMP_VTX_AUFZEICHNEN=<datei> (eine Zeile je Format:
TVtxDesc low, high, VAT g0, g1, g2 als Hex)."""
import sys

formate = []
for zeile in open(sys.argv[1]):
    teile = zeile.split()
    if len(teile) == 5 and teile not in formate:
        formate.append(teile)
z = ['// Erzeugt von werkzeuge/gx-formate.py – vorab übersetzte Eckpunkt-Lader (gx-alpha)',
     '#include <iterator>', '', '#include "VideoCommon/VertexLoaderAOTStufen.h"', '',
     'namespace', '{', 'constexpr VertexLoaderAOT::Eintrag formate[] = {']
z += [f'    WIIRECOMP_VTX_FORMAT(0x{a}u, 0x{b}u, 0x{c}u, 0x{d}u, 0x{e}u),' for a, b, c, d, e in formate]
z += ['};', '}  // namespace', '', 'namespace VertexLoaderAOT', '{',
      'extern const Eintrag* const g_formate = formate;',
      'extern const std::size_t g_formate_anzahl = std::size(formate);', '}  // namespace VertexLoaderAOT', '']
open(sys.argv[2], 'w').write('\n'.join(z))
print(f'{len(formate)} Formate')
