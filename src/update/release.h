#pragma once
#include <optional>
#include <string>

namespace potcsr::update {

// "0.6.0-beta" is older than "0.6.0", and that one than "0.10.0". A "v" in front does not matter. False if one of them is no version.
bool Newer(const std::string& version, const std::string& than);

struct Release {
  std::string version;
  std::string url;     // of the DLL
  std::string sha256;  // lower case
};

// What GitHub answers about the latest release. Nothing if it is not newer than `current`, or if it has no DLL that can be checked.
// `downloads`: the address has to begin like that.
std::optional<Release> ReadRelease(const std::string& json, const std::string& current, const std::string& downloads);

}  // namespace potcsr::update
