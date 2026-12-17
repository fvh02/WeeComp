// WiiRecomp-Generator: erzeugt C++-Code für PowerPC-Blöcke aus Dolphin-Aufzeichnungen.
//
//   wiirecomp-gen <spiel-id> <ausgabe-ordner> <aufzeichnung.bin>...
//
// Ein AOT-Block beginnt an einem aufgezeichneten Block-Einstieg und läuft linear bis zur
// ersten Instruktion, die einen Block beenden kann (gleiche Regel wie Dolphins Analyzer).
// Stufe 0: jede Instruktion ruft Dolphins Interpreter-Funktion auf. Native Übersetzungen
// einzelner Instruktionen kommen in Emit.cpp hinzu.

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <fmt/format.h>

#include "Common/GekkoDisassembler.h"
#include "Core/PowerPC/Gekko.h"
#include "Core/PowerPC/PPCTables.h"
#include "Emit.h"

namespace
{
constexpr u32 MAX_BLOCK = 1000;
constexpr u32 BLOCKS_PER_FILE = 1500;

struct Recording
{
  std::map<u32, u32> inst;     // Adresse → Instruktion
  std::set<u32> conflicting;   // Adressen mit wechselndem Inhalt
  std::set<u32> entries;
};

bool ReadRecording(const std::string& path, Recording& rec)
{
  std::ifstream f(path, std::ios::binary);
  if (!f)
    return false;
  std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
  size_t p = 0;
  auto u32at = [&](size_t o) {
    u32 v;
    std::memcpy(&v, d.data() + o, 4);
    return v;
  };
  while (p < d.size())
  {
    const char art = d[p++];
    if (art == 'B')
    {
      const u32 ea = u32at(p), n = u32at(p + 8);
      p += 12;
      rec.entries.insert(ea);
      for (u32 i = 0; i < n; ++i, p += 8)
      {
        const u32 a = u32at(p), w = u32at(p + 4);
        auto [it, neu] = rec.inst.emplace(a, w);
        if (!neu && it->second != w)
          rec.conflicting.insert(a);
      }
    }
    else if (art == 'M')
    {
      const u32 count = u32at(p);
      p += 4;
      for (u32 m = 0; m < count; ++m)
      {
        const u32 nsek = u32at(p + 8);
        p += 12 + 8 * nsek;
      }
    }
    else
    {
      fmt::print(stderr, "{}: kaputter Datensatz bei {}\n", path, p - 1);
      return false;
    }
  }
  return true;
}
}  // namespace

int main(int argc, char** argv)
{
  bool with_ref = false;
  while (argc > 1 && (std::string(argv[1]) == "--pruefen" || std::string(argv[1]) == "--opt"))
  {
    if (std::string(argv[1]) == "--pruefen")
      with_ref = true;
    else
      g_opt = true;
    ++argv;
    --argc;
  }
  if (argc < 4)
  {
    fmt::print(stderr,
               "Aufruf: wiirecomp-gen [--pruefen] [--opt] <spiel-id> <ausgabe-ordner> <aufzeichnung.bin|fehlt.txt>...\n");
    return 1;
  }
  const std::string game_id = argv[1];
  const std::filesystem::path out = argv[2];
  Recording rec;
  std::vector<u32> extra_entries;
  for (int i = 3; i < argc; ++i)
  {
    const std::string path = argv[i];
    if (path.ends_with(".txt"))
    {
      // Fehlliste der Laufzeit: eine Hex-Adresse pro Zeile
      std::ifstream f(path);
      std::string line;
      while (std::getline(f, line))
        if (!line.empty())
          extra_entries.push_back(static_cast<u32>(std::stoul(line, nullptr, 16)));
      continue;
    }
    if (!ReadRecording(path, rec))
      return 1;
  }
  for (u32 e : extra_entries)
    rec.entries.insert(e);

  // Einstiege ergänzen, wie sie der CachedInterpreter braucht:
  // Fortsetzung nach jedem Blockende und statische Sprungziele.
  const size_t recorded_entries = rec.entries.size();
  for (const auto& [a, w] : rec.inst)
  {
    const UGeckoInstruction inst{w};
    if (!PPCTables::IsValidInstruction(inst, a) || !WiiRecomp::Gen::CanEndBlock(inst, a))
      continue;
    if (rec.inst.contains(a + 4))
      rec.entries.insert(a + 4);
    u32 target = 0;
    bool has_target = false;
    if (inst.OPCD == 18)
    {
      target = (inst.AA ? 0 : a) + static_cast<u32>(static_cast<s32>(inst.LI << 8) >> 6);
      has_target = true;
    }
    else if (inst.OPCD == 16)
    {
      target = (inst.AA ? 0 : a) + static_cast<u32>(static_cast<s32>(static_cast<s16>(inst.BD << 2)));
      has_target = true;
    }
    if (has_target && rec.inst.contains(target))
      rec.entries.insert(target);
  }
  fmt::print("Einstiege: {} aufgezeichnet, {} aus Fehllisten, {} insgesamt\n", recorded_entries - extra_entries.size(),
             extra_entries.size(), rec.entries.size());

  // Blöcke bilden
  std::vector<WiiRecomp::Gen::BlockCode> blocks;
  u64 total_inst = 0;
  for (u32 entry : rec.entries)
  {
    WiiRecomp::Gen::BlockCode b{entry, {}, false};
    for (u32 a = entry; b.words.size() < MAX_BLOCK; a += 4)
    {
      auto it = rec.inst.find(a);
      if (it == rec.inst.end() || rec.conflicting.contains(a))
        break;
      const UGeckoInstruction inst{it->second};
      if (!PPCTables::IsValidInstruction(inst, a))
        break;
      b.words.push_back(it->second);
      if (WiiRecomp::Gen::CanEndBlock(inst, a))
      {
        b.ends_with_branch = true;
        break;
      }
    }
    if (b.words.empty())
      continue;
    total_inst += b.words.size();
    blocks.push_back(std::move(b));
  }

  std::filesystem::create_directories(out);
  for (const auto& e : std::filesystem::directory_iterator(out))
  {
    if (e.path().extension() == ".cpp")
      std::filesystem::remove(e.path());
  }

  WiiRecomp::Gen::Emitter emitter;
  emitter.SetBlocks(blocks);
  // Funktionsmodus: Spielfunktionen als C++-Funktionen, je Block ein Einstiegs-Stub
  const auto funcs = emitter.FindFunctions(blocks);
  emitter.FindSpinLoops(blocks);
  fmt::print("{} Zeit-Warteschleifen erkannt\n", emitter.m_spin_edges.size());
  std::vector<std::vector<u32>> stubs_of(funcs.size());
  for (u32 k = 0; k < blocks.size(); ++k)
    stubs_of[emitter.m_home[k]].push_back(k);
  u64 func_inst = 0;
  for (const auto& f : funcs)
    for (u32 k : f.blocks)
      func_inst += blocks[k].words.size();
  fmt::print("{} functions, {} instructions in functions (factor {:.2f} from shared blocks)\n",
             funcs.size(), func_inst, total_inst ? double(func_inst) / total_inst : 0.0);

  u32 nfiles = 0;
  std::string code;
  u64 in_file = 0;
  auto flush_file = [&] {
    if (code.empty())
      return;
    std::ofstream(out / fmt::format("bloecke_{:03}.cpp", nfiles++))
        << WiiRecomp::Gen::FileHeader() << code << WiiRecomp::Gen::FileFooter();
    code.clear();
    in_file = 0;
  };
  for (u32 fi = 0; fi < funcs.size(); ++fi)
  {
    code += emitter.EmitFunction(funcs[fi], fi, blocks);
    for (u32 k : stubs_of[fi])
    {
      code += emitter.EmitStub(blocks[k]);
      if (with_ref)
        code += emitter.EmitBlock(blocks[k], false);
    }
    for (u32 k : funcs[fi].blocks)
      in_file += blocks[k].words.size();
    if (in_file > 12000)
      flush_file();
  }
  flush_file();
  std::ofstream(out / "tabelle.cpp") << emitter.EmitTable(game_id, blocks, with_ref);

  const auto& st = emitter.Stats();
  fmt::print("{} blocks, {} instructions, {} files\n", blocks.size(), total_inst, nfiles + 1);
  fmt::print("nativ übersetzt: {} ({:.1f} %), Interpreter inline: {}, über Interpreter: {}\n",
             st.native, total_inst ? 100.0 * st.native / total_inst : 0.0, st.inlined,
             st.interpreted);
  for (const auto& [name, n] : st.missing_by_name)
    if (n * 1000 >= st.interpreted)
      fmt::print("  fehlt nativ: {:10} {}\n", name, n);
  return 0;
}
