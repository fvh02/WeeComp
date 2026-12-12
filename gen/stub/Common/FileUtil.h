// WeeComp: schlanker Ersatz für Dolphins FileUtil.h (nur was PPCTables.cpp braucht)
#pragma once
#include <string>
enum { D_LOGS_IDX = 0 };
namespace File
{
inline const std::string& GetUserPath(unsigned int)
{
  static const std::string leer;
  return leer;
}
}  // namespace File
