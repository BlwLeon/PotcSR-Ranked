#pragma once
#include <filesystem>
#include <format>
#include <string_view>

namespace potcsr::log {

void Open(const std::filesystem::path& folder);
void Write(std::string_view line);

template <typename... Args>
void Info(std::format_string<Args...> text, Args&&... args) {
  Write(std::format(text, std::forward<Args>(args)...));
}

}  // namespace potcsr::log
