#!/usr/bin/env python3
"""Formt Dolphins FP-/Paired-Single-Interpreter in inline-Funktionen um (runtime/InterpInline.h).

Die Rümpfe bleiben Dolphins Originalcode; nur die Signaturen werden zu freien inline-Funktionen
mit einer Struktur IC { m_ppc_state, m_mmu } statt des Interpreters. Mit konstanter Instruktion
setzt der Compiler die Felder ein und optimiert. Aufruf: interp_inline.py <dolphin-quellordner>
"""
import re, sys, pathlib

src = pathlib.Path(sys.argv[1]) / "Source/Core/Core/PowerPC/Interpreter"
files = ["Interpreter_FloatingPoint.cpp", "Interpreter_Paired.cpp", "Interpreter_LoadStorePaired.cpp"]
includes, bodies, names = set(), [], []
for f in files:
    text = (src / f).read_text()
    for inc in re.findall(r'^#include .*$', text, re.M):
        if "Interpreter/Interpreter.h" not in inc:
            includes.add(inc)
    text = re.sub(r'^#include .*$', '', text, flags=re.M)
    text = re.sub(r'^//.*SPDX.*$|^// Copyright.*$', '', text, flags=re.M)
    # Instruktionen: void Interpreter::name(Interpreter& interpreter, UGeckoInstruction inst)
    def instr(m):
        names.append(m.group(1))
        return f"[[gnu::always_inline]] inline void {m.group(1)}(IC& interpreter, UGeckoInstruction inst)"
    text = re.sub(r'void Interpreter::(\w+)\(Interpreter& interpreter, UGeckoInstruction inst\)', instr, text)
    # Helfer (statische Member): ... Interpreter::Helper_X(  → inline ... Helper_X(
    text = re.sub(r'^(template <[^>]*>\s*\n)?(inline )?(\w[\w:<>, ]*?) Interpreter::(Helper_\w+)\(',
                  lambda m: (m.group(1) or "") + f"inline {m.group(3)} {m.group(4)}(", text, flags=re.M)
    text = re.sub(r'^static ', 'static inline ', text, flags=re.M)
    # Speicherzugriffe über den schnellen Weg von WiiRecomp (FastMMU, in Native.h)
    text = text.replace("PowerPC::MMU&", "FastMMU&")
    # FPSCR-Statusbits (FPRF, FI, FR) wie Dolphins JIT nur bei eingeschalteter Genauigkeit
    guard = lambda m: "{ if (::WiiRecomp::g_fp_status) " + m.group(1) + " }"
    text = re.sub(r'(ppc_state\.UpdateFPRF(?:Single|Double)\([^;]*\);)', guard, text)
    text = re.sub(r'(ppc_state\.fpscr\.ClearFIFR\(\);)', guard, text)
    text = re.sub(r'(ppc_state\.fpscr\.F[IR] = [^;]*;)', guard, text)
    bodies.append(f"// ---- aus {f} ----\n" + text)

out = ["// Erzeugt von werkzeuge/interp_inline.py aus Dolphins Interpreter. Nicht von Hand ändern.",
       "#pragma once", ""] + sorted(includes) + [
    '#include "Core/PowerPC/Interpreter/Interpreter.h"', "",
    "namespace WiiRecomp::Inline", "{",
    "struct IC", "{", "  PowerPC::PowerPCState& m_ppc_state;", "  FastMMU& m_mmu;", "};", "",
    "#pragma clang diagnostic push", '#pragma clang diagnostic ignored "-Wunused-function"',
    ] + bodies + ["#pragma clang diagnostic pop", "}  // namespace WiiRecomp::Inline", ""]
pathlib.Path("runtime/InterpInline.h").write_text("\n".join(out))
pathlib.Path("runtime/InterpInline.namen").write_text("\n".join(sorted(set(names))) + "\n")
print(len(set(names)), "Instruktionen")
