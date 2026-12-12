// Ersatz für die Teile von Dolphins Common, die PPCTables.cpp mitzieht (Logging, Meldungen, Dateien).
#include <cstdio>
#include <filesystem>
#include <string>

#include "Common/Logging/Log.h"
#include "Common/MsgHandler.h"

namespace Common::Log
{
void GenericLogFmtImpl(LogLevel, LogType, const char*, int, fmt::string_view, const fmt::format_args&) {}
}  // namespace Common::Log

namespace Common
{
bool MsgAlertFmtImpl(bool, MsgType, Log::LogType, const char* file, int line, fmt::string_view format,
                     const fmt::format_args& args)
{
  std::fprintf(stderr, "%s:%d: %s\n", file, line, fmt::vformat(format, args).c_str());
  return true;
}
}  // namespace Common

// Pfad der Namensliste für Interpreter-Inline-Rümpfe: neben dem Programm
std::string weecomp_namen()
{
  extern std::string g_weecomp_exe_dir;
  return g_weecomp_exe_dir + "/InterpInline.namen";
}
std::string g_weecomp_exe_dir = ".";
