// WeeComp: schlanker Ersatz für Dolphins IOFile.h (Statistik-Dateien werden nie geschrieben)
#pragma once
#include <string>
#include <string_view>
#include "Common/FileUtil.h"
namespace File
{
class IOFile
{
public:
  IOFile(const std::string&, const char*) {}
  bool Open(const std::string&, const char*) { return false; }
  bool WriteString(std::string_view) { return false; }
};
}  // namespace File
