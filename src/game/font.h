#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct IDirect3DTexture9;

// The font of the game, read from its memory while it runs. Nothing of it is stored or shipped.
namespace potcsr::game {

struct Glyph {
  float x = 0, y = 0, width = 0;  // in pixels of the texture, the height is Font::line
};

struct Font {
  IDirect3DTexture9* texture = nullptr;  // white letters with a black edge
  float width = 0, height = 0;           // of the texture
  float line = 0, base = 0;              // height of a line, and of the part above the base line

  // Null for a letter that the font does not have.
  const Glyph* Find(char32_t letter) const;
  float Kerning(char32_t left, char32_t right) const;

  struct Pair {
    std::uint16_t left = 0, right = 0;  // numbers of glyphs
    float distance = 0;
  };
  std::vector<Glyph> glyphs;
  std::vector<std::uint16_t> numbers;  // glyph of every letter, kNone without one
  std::vector<Pair> pairs;             // sorted
  static constexpr std::uint16_t kNone = 0xFFFF;
};

// By the thread that draws, once per picture. Null as long as the game has not loaded its font.
const Font* GetFont();

}  // namespace potcsr::game
