// Texts, pictures and plates in the look of the game.
#pragma once
#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdint>
#include <string>

#include <imgui.h>

#include "game/font.h"
#include "ranked/session.h"
#include "ui/avatars.h"

namespace potcsr::ui {

inline constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255), kGray = IM_COL32(190, 195, 205, 255), kGold = IM_COL32(255, 205, 70, 255), kSilver = IM_COL32(200, 209, 224, 255),
                kGreen = IM_COL32(120, 230, 120, 255), kRed = IM_COL32(255, 120, 105, 255), kBlue = IM_COL32(70, 175, 235, 255),
                kFaded = IM_COL32(190, 195, 205, 80), kPlate = IM_COL32(12, 16, 26, 225);

inline constexpr std::array<ImU32, 5> kColors = {IM_COL32(150, 60, 45, 255), IM_COL32(40, 95, 150, 255), IM_COL32(60, 120, 70, 255), IM_COL32(115, 70, 140, 255),
                                         IM_COL32(150, 110, 35, 255)};

inline std::u32string Letters(const std::string& utf8) {
  std::u32string letters;
  for (std::size_t i = 0; i < utf8.size();) {
    const auto first = static_cast<unsigned char>(utf8[i++]);
    int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    char32_t letter = more ? first & (0x3F >> more) : first;
    for (; more && i < utf8.size(); --more) letter = letter << 6 | (static_cast<unsigned char>(utf8[i++]) & 0x3F);
    letters.push_back(letter);
  }
  return letters;
}

// All sizes for a picture 1080 pixels high. Texts use the font of the game, or our own as long as it is not there.
struct Canvas {
  ImDrawList* list = ImGui::GetBackgroundDrawList();
  ImVec2 size = ImGui::GetIO().DisplaySize;
  float scale = size.y / 1080;
  const game::Font* font = game::GetFont();
  static constexpr float kZoom = 1.4f;  // its letters fill little of the line, compared to other fonts

  // Calls draw(glyph, x) for every letter, in pixels of the font. Returns the width.
  template <typename F>
  float Walk(const std::string& text, F&& draw) const {
    float x = 0;
    char32_t before = 0;
    for (const char32_t letter : Letters(text)) {
      const game::Glyph* glyph = font->Find(letter);
      if (!glyph && !(glyph = font->Find('-'))) continue;
      if (before) x += font->Kerning(before, letter);
      if (letter != ' ') draw(*glyph, x);
      x += glyph->width;
      before = letter;
    }
    return x;
  }

  // Names can have letters that the font of the game does not know.
  bool Knows(const std::string& text) const {
    if (!font) return false;
    int missing = 0, all = 0;
    for (const char32_t letter : Letters(text)) ++all, missing += letter != ' ' && !font->Find(letter);
    return missing * 4 <= all;
  }

  float Width(const std::string& text, float height) const {
    if (Knows(text)) return Walk(text, [](const game::Glyph&, float) {}) * height * kZoom / font->line;
    return ImGui::GetFont()->CalcTextSizeA(height * scale, FLT_MAX, 0, text.c_str()).x / scale;
  }

  // align: 0 left, 0.5 centered, 1 right of x
  void Text(float x, float y, float height, ImU32 color, const std::string& text, float align = 0) const {
    x -= Width(text, height) * align;
    if (!Knows(text)) {
      const float px = x * scale, py = y * scale, edge = std::max(1.0f, height * scale / 18);
      list->AddText(ImGui::GetFont(), height * scale, {px + edge, py + edge}, IM_COL32(0, 0, 0, 200), text.c_str());
      list->AddText(ImGui::GetFont(), height * scale, {px, py}, color, text.c_str());
      return;
    }
    const float zoom = height * kZoom / font->line * scale, top = (y - height * (kZoom - 1) / 2) * scale;
    list->PushTextureID(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(font->texture)));
    Walk(text, [&](const game::Glyph& g, float at) {
      const ImVec2 from{x * scale + at * zoom, top}, to{from.x + g.width * zoom, from.y + font->line * zoom};
      list->PrimReserve(6, 4);
      list->PrimRectUV(from, to, {g.x / font->width, g.y / font->height}, {(g.x + g.width) / font->width, (g.y + font->line) / font->height}, color);
    });
    list->PopTextureID();
  }
  // The text, or its beginning if it is too wide.
  std::string Fit(std::string text, float height, float most) const {
    if (Width(text, height) <= most) return text;
    while (!text.empty() && Width(text + "...", height) > most) {
      while (text.size() > 1 && (text.back() & 0xC0) == 0x80) text.pop_back();  // whole letters
      text.pop_back();
    }
    return text + "...";
  }
  // Without a picture the first letter of the name
  void Picture(float x, float y, float edge, const ranked::Person& person) const {
    const ImTextureID texture = person.steam ? AvatarTexture(person.steam) : 0;
    list->AddRectFilled({(x - 3) * scale, (y - 3) * scale}, {(x + edge + 3) * scale, (y + edge + 3) * scale}, kGold, 4 * scale);
    if (texture) return list->AddImage(texture, {x * scale, y * scale}, {(x + edge) * scale, (y + edge) * scale});
    list->AddRectFilled({x * scale, y * scale}, {(x + edge) * scale, (y + edge) * scale}, kColors[static_cast<std::size_t>(std::max(0, person.id)) % kColors.size()]);
    std::size_t first = 1;
    while (first < person.name.size() && (person.name[first] & 0xC0) == 0x80) ++first;
    Text(x + edge / 2, y + edge * 0.2f, edge * 0.6f, kWhite, person.name.substr(0, first), 0.5f);
  }
  void Plate(float x, float y, float w, float h, ImU32 color = kPlate) const {
    list->AddRectFilled({x * scale, y * scale}, {(x + w) * scale, (y + h) * scale}, color, 10 * scale);
  }
  float width() const { return size.x / scale; }
};

}  // namespace potcsr::ui
