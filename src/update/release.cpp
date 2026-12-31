#include "update/release.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <tuple>

namespace potcsr::update {
namespace {

struct Version {
  std::array<int, 3> numbers{};
  std::string suffix;
};

std::optional<Version> Parse(std::string text) {
  if (text.starts_with('v')) text.erase(0, 1);
  Version v;
  int length = 0;
  if (sscanf_s(text.c_str(), "%4d.%4d.%4d%n", &v.numbers[0], &v.numbers[1], &v.numbers[2], &length) != 3 || !length) return std::nullopt;
  if (std::ranges::any_of(v.numbers, [](int n) { return n < 0; })) return std::nullopt;
  v.suffix = text.substr(static_cast<std::size_t>(length));
  if (!v.suffix.empty() && v.suffix[0] != '-') return std::nullopt;
  return v;
}

}  // namespace

bool Newer(const std::string& version, const std::string& than) {
  const auto a = Parse(version), b = Parse(than);
  if (!a || !b) return false;
  return std::tuple(a->numbers, a->suffix.empty(), a->suffix) > std::tuple(b->numbers, b->suffix.empty(), b->suffix);
}

std::optional<Release> ReadRelease(const std::string& text, const std::string& current, const std::string& downloads) {
  try {
    const auto json = nlohmann::json::parse(text);
    Release release{.version = json.at("tag_name").get<std::string>()};
    if (!Newer(release.version, current)) return std::nullopt;
    if (release.version.starts_with('v')) release.version.erase(0, 1);
    for (const auto& asset : json.at("assets")) {
      if (asset.at("name") != "XINPUT1_3.dll") continue;
      const auto digest = asset.at("digest").get<std::string>();
      constexpr std::string_view kKind = "sha256:";
      release.url = asset.at("browser_download_url").get<std::string>();
      if (!digest.starts_with(kKind) || digest.size() != kKind.size() + 64 || !release.url.starts_with(downloads)) return std::nullopt;
      release.sha256 = digest.substr(kKind.size());
      return release;
    }
  } catch (const nlohmann::json::exception&) {
  }
  return std::nullopt;
}

}  // namespace potcsr::update
