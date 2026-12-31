#pragma once
#include <filesystem>
#include <string>

namespace potcsr {

// Every copy of the game has its own number, and with it its own log and save games.
// Set with -potcsr-instance=2 on the command line, or POTCSR_INSTANCE in the environment. Default 1.
struct Options {
  int instance = 1;
  std::filesystem::path folder;  // log, dumps, screenshots
  std::string save_folder;       // below %APPDATA%\PotcSR
};

std::wstring ParseText(const std::wstring& command_line, const std::wstring& option);  // -option=text, "_" stands for a space
int ParseInstance(const std::wstring& command_line, const std::wstring& environment);
const Options& GetOptions();

}  // namespace potcsr
