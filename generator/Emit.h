// WiiRecomp-Generator: Codeerzeugung
#pragma once

// --opt: siehe Emit.cpp
extern bool g_opt;

#include <map>
#include <set>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Common/CommonTypes.h"
#include "Core/PowerPC/Gekko.h"

namespace WiiRecomp::Gen
{
struct BlockCode
{
  u32 address;
  std::vector<u32> words;
  bool ends_with_branch;
};

struct Stats
{
  u64 native = 0;
  u64 interpreted = 0;
  u64 inlined = 0;
  std::map<std::string, u64> missing_by_name;
};

bool CanEndBlock(UGeckoInstruction inst, u32 address);

// Native Übersetzung einer Instruktion (Native.cpp). Leer = über den Interpreter.
std::optional<std::string> EmitNative(UGeckoInstruction inst, u32 address);

std::string FileHeader();
std::string FileFooter();

struct BodyInfo
{
  UGeckoInstruction last{0};
  u32 last_addr = 0;
  u32 next = 0;
};

struct Func
{
  u32 entry;
  std::vector<u32> blocks;  // Indizes in die Blockliste
};

class Emitter
{
public:
  // Funktionsmodus: Blöcke zu Spielfunktionen gruppieren, eine C++-Funktion je Gruppe
  std::vector<Func> FindFunctions(const std::vector<BlockCode>& blocks);
  std::string EmitFunction(const Func& f, u32 func_index, const std::vector<BlockCode>& blocks);
  std::string EmitStub(const BlockCode& b);  // b_X → Heimatfunktion
  std::vector<u32> m_home;                   // Block → Heimatfunktion
  void FindSpinLoops(const std::vector<BlockCode>& blocks);
  std::set<std::pair<u32, u32>> m_spin_edges;  // (Blockadresse, Rücksprungziel) von Zeit-Warteschleifen
  std::vector<u32> m_func_entry;             // Funktion → Einstiegsadresse

  // Blockadressen → Index (für Verkettung); vor EmitBlock setzen
  void SetBlocks(const std::vector<BlockCode>& blocks);

  std::string EmitBlock(const BlockCode& b, bool native = true);
  std::string EmitTable(const std::string& game_id, const std::vector<BlockCode>& blocks,
                        bool with_ref);
  const struct Stats& Stats() const { return m_stats; }

private:
  std::string BlockBody(const BlockCode& b, bool native, BodyInfo& info_out);
  u32 OpIndex(u32 word);
  std::unordered_map<u32, u32> m_block_index;
  std::unordered_map<u32, u32> m_op_index;
  std::vector<u32> m_op_words;
  struct Stats m_stats;
};
}  // namespace WiiRecomp::Gen
