# Erzeugt runtime/Mathe.h: Schnellwege für SDK-Matrixfunktionen aus ihren Befehlswörtern.
# Die Signaturen (gleiche Wörter) stehen auch in generator/Emit.cpp (MatheSignaturen).
import os
FUNKS = {
 'PSMTXCopy': ('e0030000 f0040000 e0230008 f0240008 e0430010 f0440010 e0630018 f0640018 e0830020 f0840020 e0a30028 f0a40028 4e800020', {}),
 'PSMTXConcat': ('9421ffc0 e0030000 d9c10008 e0c40000 3cc08038 e0e40008 d9e10010 38c65a08 dbe10028 e1040010 11860018 e0430010 11a70018 e3e60000 11c60098 e1240018 11e70098 e0230008 1188601e e0630018 11c8709e e1440020 11a9681e e1640028 11e9789e e0830020 e0a30028 118a605c 11ab685c 11ca70dc 11eb78dc f1850000 10460118 11bf685e 10070118 f1c50010 11ff78de f1a50008 1048111e 1009011e 104a115c c9c10008 f1e50018 100b015c f0450020 101f015e c9e10010 f0050028 cbe10028 38210040 4e800020', {4,7}),
 'PSMTXMultVec': ('e0040000 e0430000 e0248008 10820032 e0630008 10a3207a e1030010 10c52994 e1230018 11480032 f0c58000 1169507a e0430020 118b5b14 e0630028 10820032 f1858004 10a3207a 10c52994 f0c58008 4e800020', set()),
}
PSXO = {12:'ps_muls0',13:'ps_muls1',14:'ps_madds0',15:'ps_madds1',10:'ps_sum0',11:'ps_sum1',25:'ps_mul',29:'ps_madd',28:'ps_msub',21:'ps_add',20:'ps_sub'}
def sx(v,b): return v-(1<<b) if v&(1<<(b-1)) else v
out=['// Erzeugt von werkzeuge/mathe-gen.py: Schnellwege für SDK-Matrixfunktionen (PSMTX*).',
 '// Gleiche Rechnung wie der übersetzte Code (Dolphins Interpreter-Rümpfe), aber Speicherseiten,',
 '// FPU- und GQR-Zustand werden einmal vorab geprüft statt nach jedem Befehl. Liefert false, wenn',
 '// der Schnellweg nicht passt; dann läuft der übersetzte Code.',
 '#pragma once','','#include <cstdlib>','','namespace WiiRecomp::Gen::Mathe','{',
 'inline bool An()','{','  static const bool an = [] { const char* e = std::getenv("WIIRECOMP_NATIV"); return e && e[0] == \'1\'; }();','  return an;','}','',
 '// Host-Zeiger für [ea, ea+n), wenn ganz in einer gecachten Seite',
 'inline u8* Bereich(const PowerPC::PowerPCState& ppc, const Ctx& c, u32 ea, u32 n)','{',
 '  const u32 off = ea & (PowerPC::BAT_PAGE_SIZE - 1);','  u8* page = HostPage(ppc, c, ea);',
 '  return (page && off <= PowerPC::BAT_PAGE_SIZE - n) ? page + off : nullptr;','}','']
sig_out=[]
for name,(ws,masked) in FUNKS.items():
    w=[int(x,16) for x in ws.split()]
    regs={}  # symbolische Integer-Register: 'r1','r3'.. -> Ausdruck
    cyc=ls=fp=0
    body=[]; accesses=[]  # (base_expr_var, offset, size)
    # Integer-Register in lokale Variablen
    used=set()
    for x in w:
        op=x>>26
        if op in (56,60,54,50,37,14,15): used.add((x>>16)&31)
    lines=[f'  u32 g{r} = ppc.gpr[{r}];' for r in sorted(used|{1})]
    pre=[]; ex=[]
    zugriff=lambda: sum(1 for e in pre if e[0]!='#SET')-1  # Index in p[] des zuletzt angehängten Zugriffs
    for i,x in enumerate(w):
        op=x>>26; cyc+=1
        rd=(x>>21)&31; ra=(x>>16)&31
        if op==56 or op==60:  # psq_l / psq_st
            W=(x>>15)&1; I=(x>>12)&7; d=sx(x&0xfff,12); n=4 if W else 8
            ls+=1; fp+=1
            assert I==0
            ea=f'g{ra} + {d & 0xffffffff:#x}u'
            pre.append((ea,n))
            if op==56:
                if W: ex.append(f'  {{ const u32 v = LoadFrom<u32>(p[{zugriff()}], 0); ppc.ps[{rd}].SetBoth(std::bit_cast<double>(ConvertToDouble(v)), 1.0); }}')
                else: ex.append(f'  {{ const u64 v = LoadFrom<u64>(p[{zugriff()}], 0); ppc.ps[{rd}].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }}')
            else:
                if W: ex.append(f'  StoreTo<u32>(p[{zugriff()}], 0, ConvertToSingleFTZ(ppc.ps[{rd}].PS0AsU64()));')
                else: ex.append(f'  StoreTo<u64>(p[{zugriff()}], 0, (u64{{ConvertToSingleFTZ(ppc.ps[{rd}].PS0AsU64())}} << 32) | u64{{ConvertToSingleFTZ(ppc.ps[{rd}].PS1AsU64())}});')
        elif op==54 or op==50:  # stfd / lfd
            d=sx(x&0xffff,16); ls+=1; fp+=1
            pre.append((f'g{ra} + {d & 0xffffffff:#x}u',8))
            if op==54: ex.append(f'  StoreTo<u64>(p[{zugriff()}], 0, ppc.ps[{rd}].PS0AsU64());')
            else: ex.append(f'  ppc.ps[{rd}].SetPS0(LoadFrom<u64>(p[{zugriff()}], 0));')
        elif op==37:  # stwu
            d=sx(x&0xffff,16); ls+=1
            pre.append((f'g{ra} + {d & 0xffffffff:#x}u',4))
            ex.append(f'  StoreTo<u32>(p[{zugriff()}], 0, g{rd}); g{ra} = g{ra} + {d & 0xffffffff:#x}u;')
            # danach gilt g1 neu: für spätere Vorprüfungen ebenfalls
            pre.append(('#SET', f'g{ra} = g{ra} + {d & 0xffffffff:#x}u;'))
        elif op==15:  # addis/lis
            d=x&0xffff
            if i in masked: imm=f'(w{i} & 0xffffu) << 16'
            else: imm=f'{(d<<16)&0xffffffff:#x}u'
            src='0u' if ra==0 else f'g{ra}'
            ex.append(f'  g{rd} = {src} + ({imm});'); pre.append(('#SET', f'g{rd} = {src} + ({imm});'))
        elif op==14:  # addi
            d=sx(x&0xffff,16)
            if i in masked: imm=f'u32(s32(s16(w{i} & 0xffffu)))'
            else: imm=f'{d & 0xffffffff:#x}u'
            src='0u' if ra==0 else f'g{ra}'
            ex.append(f'  g{rd} = {src} + {imm};'); pre.append(('#SET', f'g{rd} = {src} + {imm};'))
        elif op==4:
            xo=(x>>1)&31; fp+=1
            ex.append(f'  {{ FastMMU m{{ppc, c}}; Inline::IC ic{{ppc, m}}; Inline::{PSXO[xo]}(ic, UGeckoInstruction{{{x:#010x}u}}); }}')
        elif x==0x4e800020:
            pass
        else: raise SystemExit(f'{name}: unbekannt {x:08x}')
    # Vorprüfung: Integer-Register simulieren (Kopien), Zeiger sammeln
    acc=[e for e in pre if e[0]!='#SET']
    params=', '.join(f'u32 w{i}' for i in sorted(masked))
    out.append(f'// {name}')
    out.append(f'inline bool {name}(PowerPC::PowerPCState& ppc, const Ctx& c{", "+params if params else ""})')
    out.append('{')
    out.append('  if (!ppc.msr.FP || HID2(ppc).LSQE == 0 || (ppc.spr[SPR_GQR0] & 0x70007u) != 0) [[unlikely]]')
    out.append('    return false;')
    out += lines
    out.append(f'  u8* p[{len(acc)}];')
    k=0
    out.append('  {')
    out += ['  '+l for l in lines]
    for e in pre:
        if e[0]=='#SET': out.append('    '+e[1])
        else:
            out.append(f'    if (!(p[{k}] = Bereich(ppc, c, {e[0]}, {e[1]}))) [[unlikely]] return false;'); k+=1
    out.append('  }')
    out += ex
    out.append('  ppc.gpr[1] = g1;')
    for r in sorted(used-{1}): out.append(f'  ppc.gpr[{r}] = g{r};')

    out.append('  ppc.npc = ppc.spr[SPR_LR] & ~3u;')
    out.append(f'  return ExitEnd(ppc, {cyc}, {ls}, {fp});')
    out.append('}')
    out.append('')
    sig_out.append((name,w,sorted(masked)))
out.append('}  // namespace WiiRecomp::Gen::Mathe')
open(os.path.join(os.path.dirname(__file__), '..', 'runtime', 'Mathe.h'),'w').write('\n'.join(out)+'\n')
