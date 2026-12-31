#include "core/sha256.h"

#include <windows.h>
#include <bcrypt.h>

#include <format>
#include <fstream>
#include <vector>

namespace potcsr {

std::string Sha256File(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return {};
  BCRYPT_HASH_HANDLE hash = nullptr;
  if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) < 0) return {};

  std::vector<char> buffer(1 << 20);
  bool ok = true;
  while (ok && file) {
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto n = static_cast<ULONG>(file.gcount());
    if (n > 0) ok = BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()), n, 0) >= 0;
  }
  UCHAR digest[32]{};
  ok = ok && file.eof() && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0;
  BCryptDestroyHash(hash);
  if (!ok) return {};

  std::string hex;
  for (const UCHAR byte : digest) hex += std::format("{:02x}", byte);
  return hex;
}

}  // namespace potcsr
