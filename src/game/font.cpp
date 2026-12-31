#include "game/font.h"

#include <algorithm>

#include "core/log.h"
#include "game/game.h"
#include "game/offsets.h"

namespace potcsr::game {
namespace {

template <typename T>
T Read(std::uintptr_t address) {
  T value{};
  return SafeRead(address, &value, sizeof(value)) ? value : T{};
}

struct GameFont {
  char unknown_00[0xC];
  int glyph_count, letter_count;
  float line, base, space;
  std::uintptr_t pairs;  // {int count; Pair*}
  char unknown_24[0x10];
  std::uintptr_t glyphs, letters;  // Glyph[], {uint16 letter, uint16 glyph}[]
  char unknown_3c[4];
  std::uintptr_t material;
};
static_assert(offsetof(GameFont, material) == 0x40);

struct GameTexture {
  int width, height;
  char unknown_08[0x1C];
  int id;
  char unknown_28[0x2C];
  std::uintptr_t resource;
};
static_assert(offsetof(GameTexture, id) == 0x24 && offsetof(GameTexture, resource) == 0x54);

bool ReadTables(const GameFont& from, Font& to) {
  struct Letter { std::uint16_t letter, glyph; };
  if (from.glyph_count <= 0 || from.glyph_count > 20000 || from.letter_count <= 0 || from.letter_count > 20000 || from.line <= 0) return false;
  to.glyphs.resize(static_cast<std::size_t>(from.glyph_count));
  std::vector<Letter> letters(static_cast<std::size_t>(from.letter_count));
  if (!SafeRead(from.glyphs, to.glyphs.data(), to.glyphs.size() * sizeof(Glyph)) ||
      !SafeRead(from.letters, letters.data(), letters.size() * sizeof(Letter))) {
    return false;
  }
  to.numbers.assign(0x10000, Font::kNone);
  for (const Letter& l : letters) if (l.glyph < to.glyphs.size()) to.numbers[l.letter] = l.glyph;
  const int count = from.pairs ? Read<int>(from.pairs) : 0;
  to.pairs.assign(static_cast<std::size_t>(std::clamp(count, 0, 20000)), {});
  if (!SafeRead(Read<std::uintptr_t>(from.pairs + 4), to.pairs.data(), to.pairs.size() * sizeof(Font::Pair))) to.pairs.clear();
  std::ranges::sort(to.pairs, {}, [](const Font::Pair& p) { return p.left << 16 | p.right; });
  to.line = from.line;
  to.base = from.base;
  return true;
}

}  // namespace

const Glyph* Font::Find(char32_t letter) const {
  const std::uint16_t number = letter < numbers.size() ? numbers[letter] : kNone;
  return number == kNone ? nullptr : &glyphs[number];
}

float Font::Kerning(char32_t left, char32_t right) const {
  if (left >= numbers.size() || right >= numbers.size()) return 0;
  const int key = numbers[left] << 16 | numbers[right];
  const auto found = std::ranges::lower_bound(pairs, key, {}, [](const Pair& p) { return p.left << 16 | p.right; });
  return found != pairs.end() && (found->left << 16 | found->right) == key ? found->distance : 0;
}

const Font* GetFont() {
  static Font font;
  static std::uintptr_t known = 0;
  const auto address = Read<std::uintptr_t>(kFont);
  GameFont now;
  if (!address || !SafeRead(address, &now, sizeof(now))) return nullptr;
  // The texture is looked up every time, the game may create it again.
  const int id = Read<int>(now.material + kMaterialTexture);
  GameTexture texture{};
  if (id <= 0 || id > Read<int>(kTextureCount)) return nullptr;
  if (!SafeRead(Read<std::uintptr_t>(Read<std::uintptr_t>(kTextures) + static_cast<std::uintptr_t>(id - 1) * 4), &texture, sizeof(texture)) || texture.id != id) return nullptr;
  font.texture = Read<IDirect3DTexture9*>(texture.resource + kResourceTexture);
  if (!font.texture || texture.width <= 0 || texture.height <= 0) return nullptr;
  font.width = static_cast<float>(texture.width);
  font.height = static_cast<float>(texture.height);
  if (address != known) {
    if (!ReadTables(now, font)) return nullptr;
    known = address;
    log::Info("font: {} glyphs, {}x{}, {} pairs", font.glyphs.size(), texture.width, texture.height, font.pairs.size());
  }
  return &font;
}

}  // namespace potcsr::game
