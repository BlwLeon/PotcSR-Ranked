#pragma once
#include <filesystem>
#include <string>

namespace potcsr {

// Lower-case hex digest, empty on any error.
std::string Sha256File(const std::filesystem::path& path);

}  // namespace potcsr
