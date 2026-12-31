#include "game/menus.h"

#include <array>
#include <cstring>
#include <utility>

#include "core/log.h"
#include "game/font.h"
#include "game/game.h"
#include "game/import.h"
#include "game/offsets.h"

namespace potcsr::game {
namespace {

using Byte = std::uint8_t;

template <typename T>
T& Field(void* object, std::size_t offset) {
  return *reinterpret_cast<T*>(static_cast<Byte*>(object) + offset);
}

// --- Pause menu

using PageFunction = void (*)(void* menu);
PageFunction g_draw = nullptr, g_update = nullptr;
std::string g_pause_title, g_pause_back;
std::vector<PauseRow> g_rows;
bool g_rows_open = false;  // the page behind the title
int g_armed = -1;  // waits for the second press
int g_choice = -1;
bool g_pause_to_top = false;  // the rows of our page are others now

// Where the game has the extras and "drop out". Speedrunners press these blindly.
constexpr int kTitleRow = 2, kDropOutRow = 3;

// Logs a player out, with two players only. Joining again at the right moment skips camera rides, speedruns need that.
bool HasDropOut() { return *reinterpret_cast<const int*>(kPausedByNobody) == 0 && reinterpret_cast<int (*)()>(kCountPlayers)() > 1; }

bool DropOutRefused() {
  void* const owner = *reinterpret_cast<void* const*>(kDropOutOwner);
  void* const child = owner ? Field<void*>(owner, kDropOutChild) : nullptr;
  if (child && reinterpret_cast<bool(__thiscall*)(void*)>(kDropOutBusy)(child)) return true;
  void* const game = *reinterpret_cast<void* const*>(kDropOutGame);
  if (reinterpret_cast<bool(__thiscall*)(void*)>(Field<void*>(Field<void*>(game, 0), kDropOutGameSlot))(game)) return true;
  return *reinterpret_cast<const int*>(kDropOutLocked) != 0;
}

void PlaySelectSound() { *reinterpret_cast<int*>(kPendingSound) = *reinterpret_cast<const int*>(kSelectSound); }

void MovePauseCursor(void* menu, int row) {
  Field<int>(menu, kMenuCursor) = row;
  Field<std::int16_t>(menu, kMenuRowNow) = static_cast<std::int16_t>(row);
}

void DrawPause(void* menu) {
  if (std::exchange(g_pause_to_top, false) && g_rows_open) MovePauseCursor(menu, 0);
  if (g_rows.empty()) return g_draw(menu);
  if (Field<int>(menu, kMenuCursor) != g_armed) g_armed = -1;
  // As in 0x9351B5
  *reinterpret_cast<Byte*>(kRowColor + 1) = 0;
  *reinterpret_cast<Byte*>(kRowColor + 2) = 0xFF;
  *reinterpret_cast<Byte*>(kRowColor) = 0x3F;
  const auto row = reinterpret_cast<void (*)(void*, const char*)>(kDrawRow);
  const auto text = [](int id) { return (*reinterpret_cast<const char* const* const*>(kTexts + 4))[id]; };
  if (g_rows_open) {
    for (int i = 0; i < static_cast<int>(g_rows.size()); ++i) {
      const PauseRow& own = g_rows[static_cast<std::size_t>(i)];
      row(menu, (i == g_armed ? own.confirm : own.text).c_str());
    }
    row(menu, g_pause_back.c_str());
  } else {
    row(menu, text(kTextResume));
    row(menu, text(kTextOptions));
    row(menu, g_pause_title.c_str());
    if (HasDropOut()) {
      if (DropOutRefused()) {
        const auto alpha = static_cast<Byte>(*reinterpret_cast<const int*>(kMenuAlpha) * *reinterpret_cast<const double*>(kGreyFactor));
        reinterpret_cast<void (*)(void*, const char*, int)>(kDrawGreyRow)(menu, text(kTextDropOut), alpha);
      } else {
        row(menu, text(kTextDropOut));
      }
    }
  }
  // Last row, as in 0x93534E
  Field<std::int16_t>(menu, kMenuLastRow) = static_cast<std::int16_t>(Field<std::int16_t>(menu, kMenuRowsDrawn) + Field<std::int16_t>(menu, kMenuFirstRow) - 1);
}

void OpenPauseRows(void* menu, bool open) {
  g_rows_open = open;
  g_armed = -1;
  MovePauseCursor(menu, open ? 0 : kTitleRow);
  PlaySelectSound();
}

void UpdatePause(void* menu) {
  if (g_rows_open && Field<int>(menu, kMenuBack)) return OpenPauseRows(menu, false);
  if (g_rows.empty() || !Field<int>(menu, kMenuSelect)) return g_update(menu);
  int& cursor = Field<int>(menu, kMenuCursor);
  if (!g_rows_open) {
    if (cursor == kTitleRow) return OpenPauseRows(menu, true);
    if (cursor < kTitleRow) return g_update(menu);
    if (!HasDropOut()) return;
    cursor = *reinterpret_cast<const int*>(kNoExtrasRow) ? 2 : 3;  // its place in the menu of the game
    g_update(menu);
    MovePauseCursor(menu, HasDropOut() ? kDropOutRow : 0);  // the row is gone now
    log::Info("pause menu: drop out, {} players left", reinterpret_cast<int (*)()>(kCountPlayers)());
    return;
  }
  const int row = cursor;
  if (row < 0 || row >= static_cast<int>(g_rows.size())) return OpenPauseRows(menu, false);
  const PauseRow& own = g_rows[static_cast<std::size_t>(row)];
  if (!own.confirm.empty() && g_armed != row) {
    g_armed = row;
    return PlaySelectSound();
  }
  g_armed = -1;
  g_choice = row;
  if (!own.closes) return PlaySelectSound();
  g_rows_open = false;
  cursor = 0;  // "resume" closes the menu
  g_update(menu);
}

void HookPause() {
  const int count = *reinterpret_cast<const int*>(kPageCount);
  auto* const pages = reinterpret_cast<Page*>(kPages);
  for (int i = 0; i < count && i < kMaxPages; ++i) {
    if (pages[i].id != kPausePage || pages[i].draw != reinterpret_cast<void*>(kPauseDraw) || pages[i].update != reinterpret_cast<void*>(kPauseUpdate)) continue;
    g_draw = reinterpret_cast<PageFunction>(pages[i].draw);
    g_update = reinterpret_cast<PageFunction>(pages[i].update);
    pages[i].draw = reinterpret_cast<void*>(&DrawPause);
    pages[i].update = reinterpret_cast<void*>(&UpdatePause);
    log::Write("pause menu: ready");
    return;
  }
}

// --- Title menu

constexpr char kEntryName[] = "PotcSR.Ranked";
constexpr char kEntryText[] = "PotcSR Ranked";
constexpr std::uint32_t kAllPlatforms = 0xFFFFFFFF;
using MenuEvent = int(__thiscall*)(void* menu, int event, void* data);
MenuEvent g_event = nullptr;
TitleMenu g_title;
void* g_main_menu = nullptr;

std::vector<std::string> g_title_rows;
std::array<std::string, kMaxTitleRows> g_shown_rows;  // the widgets point to these
std::vector<std::pair<std::string, std::uint32_t>> g_hidden;  // entries of others and their platforms
bool g_open = false;       // our page
bool g_lay_out = false;    // wanted for the next frame, not in the middle of an event
int g_cursor = -1;         // row after the next layout, -1: as the game wants
int g_row_before = 0;      // where the cursor goes when our page closes
int g_title_choice = -1;

std::string RowName(int row) { return std::string("PotcSR.Row") + static_cast<char>('0' + row); }

void* TitleFlow() { return *reinterpret_cast<void* const*>(kTitleFlow); }

void* OpenPages() {
  auto* const gui = *reinterpret_cast<Byte* const*>(kGui);
  return gui ? gui + kOpenPages : nullptr;
}

bool IsMainMenu(void* menu) {
  std::uintptr_t name = 0;
  char text[9]{};
  return SafeRead(reinterpret_cast<std::uintptr_t>(menu) + kWidgetName, &name, sizeof(name)) && SafeRead(name + 2, text, sizeof(text)) &&
         std::memcmp(text, "MainMenu", sizeof(text)) == 0;
}

// CString of a widget
std::string NameOf(void* widget) {
  std::uintptr_t name = 0;
  char text[32]{};
  if (!widget || !SafeRead(reinterpret_cast<std::uintptr_t>(widget) + kWidgetName, &name, sizeof(name))) return {};
  for (std::size_t i = 0; i + 1 < sizeof(text); ++i) {
    if (!SafeRead(name + 2 + i, text + i, 1) || !text[i]) break;
  }
  return text;
}

void* EntryUnderCursor(void* menu) { return reinterpret_cast<void*(__thiscall*)(void*, int)>(kEntryUnderCursor)(menu, -1); }

void* FindEntry(void* menu, const char* name) { return reinterpret_cast<void*(__thiscall*)(void*, const char*)>(kFindMenuEntry)(menu, name); }

void AddEntry(void* menu, void* model, void* after, const std::string& name) {
  void* const memory = reinterpret_cast<void* (*)(std::size_t)>(kGuiAllocate)(kMenuEntrySize);
  void* const entry = reinterpret_cast<void*(__thiscall*)(void*, void*)>(kCopyMenuEntry)(memory, model);
  const auto set_text = reinterpret_cast<void*(__thiscall*)(void*, const char*)>(kSetGuiText);
  Field<void*>(entry, kEntryOwned) = nullptr;  // still belongs to the model
  set_text(static_cast<Byte*>(entry) + kWidgetNameText, name.c_str());
  set_text(static_cast<Byte*>(entry) + kEntryLabel, name.c_str());
  set_text(static_cast<Byte*>(entry) + kEntryPage, "");
  reinterpret_cast<void(__thiscall*)(void*, void*, void*)>(kInsertMenuEntry)(static_cast<Byte*>(menu) + kMenuEntries, entry, after);
}

void AddEntries(void* menu) {
  void* const model = FindEntry(menu, "Options");
  if (!model) return log::Write("title menu: no entry to copy");
  for (int row = 0; row < kMaxTitleRows; ++row) AddEntry(menu, model, nullptr, RowName(row));
  AddEntry(menu, model, Field<void*>(model, kEntryPrevious), kEntryName);  // above the options, so below "load game"
  Field<std::uint32_t>(FindEntry(menu, kEntryName), kEntryPlatforms) = kAllPlatforms;
  g_hidden.clear();
  g_open = false;
  log::Write("title menu: entries added");
}

// Shows either our rows or everything else. The other entries may belong to another mod.
void ChooseEntries(void* menu) {
  if (!g_open) {
    for (const auto& [name, platforms] : g_hidden) {
      if (void* const entry = FindEntry(menu, name.c_str())) Field<std::uint32_t>(entry, kEntryPlatforms) = platforms;
    }
    g_hidden.clear();
  } else if (g_hidden.empty()) {
    for (void* entry = Field<void*>(menu, kMenuFirstEntry); entry; entry = Field<void*>(entry, kEntryNext)) {
      const std::string name = NameOf(entry);
      if (name.starts_with("PotcSR.Row")) continue;
      g_hidden.emplace_back(name, std::exchange(Field<std::uint32_t>(entry, kEntryPlatforms), 0));
    }
  }
  for (int row = 0; row < kMaxTitleRows; ++row) {
    if (void* const entry = FindEntry(menu, RowName(row).c_str())) {
      Field<std::uint32_t>(entry, kEntryPlatforms) = g_open && row < static_cast<int>(g_title_rows.size()) ? kAllPlatforms : 0;
    }
  }
}

// The label is a key for the translations, ours have none.
void SetText(void* menu, const char* name, const char* text) {
  void* const entry = FindEntry(menu, name);
  void* const visual = entry ? Field<void*>(entry, kEntryVisual) : nullptr;
  void* const widget = visual ? reinterpret_cast<void*(__thiscall*)(void*, const char*)>(kFindWidget)(visual, "Text") : nullptr;
  if (widget) Field<const char*>(widget, kWidgetText) = text;
}

void SetTexts(void* menu) {
  if (!g_open) return SetText(menu, kEntryName, kEntryText);
  for (std::size_t row = 0; row < g_title_rows.size(); ++row) {
    g_shown_rows[row] = g_title_rows[row];
    SetText(menu, RowName(static_cast<int>(row)).c_str(), g_shown_rows[row].c_str());
  }
}

void MoveCursor(void* menu, int row) {
  const auto mark = reinterpret_cast<void(__thiscall*)(void*, int, int, int, int)>(kMarkEntry);
  mark(menu, 0, -1, 0, 0);
  reinterpret_cast<void(__thiscall*)(void*, int, int, int)>(kSetMenuCursor)(menu, 0, row, 1);
  mark(menu, 1, -1, 0, 0);
}

void OpenRows(bool open) {
  g_open = open;
  g_lay_out = true;
}

// Only for the main menu. True: the game shall not see it.
bool OwnInput(void* menu, int event) {
  constexpr int kSelect = 0x11, kBack = 0x12;
  if (g_lay_out) return true;
  if (event == kBack && g_open) {
    PlaySelectSound();
    OpenRows(false);
    return true;
  }
  if (event != kSelect) return false;
  const std::string name = NameOf(EntryUnderCursor(menu));
  if (!g_open && name != kEntryName) return false;
  PlaySelectSound();
  if (g_open) {
    for (int row = 0; row < kMaxTitleRows; ++row) if (name == RowName(row)) g_title_choice = row;
  } else {
    g_row_before = Field<int>(menu, kMenuRow);
    OpenRows(true);
  }
  return true;
}

int __fastcall MenuEventDetour(void* menu, void*, int event, void* data) {
  constexpr int kShow = 5, kFirstInput = 0xB, kLastInput = 0x14;
  const bool input = event >= kFirstInput && event <= kLastInput;
  if ((event != kShow && !input) || !IsMainMenu(menu)) return g_event(menu, event, data);
  if (input && OwnInput(menu, event)) return 1;
  if (event == kShow) {
    if (!FindEntry(menu, kEntryName)) AddEntries(menu);
    ChooseEntries(menu);
    // Six rows reach down to the hint of the game, "select (enter)" would be written over the last one.
    static const float distance = Field<float>(menu, kMenuRowDistance);
    Field<float>(menu, kMenuRowDistance) = g_open && g_title_rows.size() > 5 ? distance * 5 / static_cast<float>(g_title_rows.size()) : distance;
  }
  const int result = g_event(menu, event, data);
  if (event == kShow) {
    g_main_menu = menu;
    SetTexts(menu);
    ++g_title.shown;
  }
  return result;
}

}  // namespace

bool InstallMenus() {
  std::uintptr_t now = 0;
  if (!SafeRead(kMenuEventSlot, &now, sizeof(now)) || !now) return false;
  g_event = reinterpret_cast<MenuEvent>(now);  // another mod may have been here first
  return ReplaceImport(kMenuEventSlot, reinterpret_cast<void*>(&MenuEventDetour)) != nullptr;
}

void WatchMenus() {
  if (!g_draw) HookPause();
  if (*reinterpret_cast<const int*>(kMenuDepth) == 0) g_rows_open = false;  // the start button closes the menu from every page
  void* const flow = TitleFlow();
  g_title.open = flow && Field<int>(flow, kFlowPage) == kPageMainMenu;
  if (!g_title.open) {
    g_title.entry.clear();
    g_open = g_lay_out = false;  // the next time it starts with the entries of the game
    g_cursor = -1;
    return;
  }
  if (std::exchange(g_lay_out, false)) {
    void* const pages = OpenPages();
    void* const page = reinterpret_cast<void*(__thiscall*)(void*, const char*)>(kFindPage)(pages, "MainMenuScreen");
    if (!page) return log::Write("title menu: no page to show");
    reinterpret_cast<void(__thiscall*)(void*, void*, int, int, int)>(kShowPage)(pages, page, 0, 2, 0);
    g_cursor = g_open ? 0 : g_row_before;
  } else if (g_cursor >= 0 && g_main_menu) {
    MoveCursor(g_main_menu, std::exchange(g_cursor, -1));
  }
  if (g_main_menu) g_title.entry = NameOf(EntryUnderCursor(g_main_menu));
}

std::vector<std::string> TitleRows() { return g_title_rows; }

// Names of players can have letters that the font of the game lacks.
std::string Printable(const std::string& text) {
  const Font* font = GetFont();
  if (!font) return text;
  std::string result;
  for (std::size_t i = 0; i < text.size();) {
    const auto first = static_cast<unsigned char>(text[i]);
    const std::size_t length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 1;
    char32_t letter = length > 1 ? first & (0x7F >> length) : first;
    for (std::size_t k = 1; k < length && i + k < text.size(); ++k) letter = letter << 6 | (static_cast<unsigned char>(text[i + k]) & 0x3F);
    result += letter == ' ' || font->Find(letter) ? text.substr(i, length) : "-";
    i += length;
  }
  return result;
}

void SetTitleRows(std::vector<std::string> rows) {
  for (auto& row : rows) row = Printable(row);
  if (rows == g_title_rows) return;
  const bool same_size = rows.size() == g_title_rows.size();
  g_title_rows = std::move(rows);
  if (!g_open || !g_title.open || !g_main_menu) return;
  if (same_size) SetTexts(g_main_menu);
  else g_lay_out = true;
}

int TakeTitleChoice() { return std::exchange(g_title_choice, -1); }

bool TitleRowsOpen() { return g_open; }

void TitleCursorToTop() {
  if (g_open) g_cursor = 0;
}

void CloseTitleRows() {
  if (g_open) OpenRows(false);
}

void CloseTitlePages() {
  void* const flow = TitleFlow();
  if (!flow) return;
  int& wanted = Field<int>(flow, kFlowWanted);
  const int page = wanted >= 0 ? wanted : Field<int>(flow, kFlowPage);
  if (page <= 0) return;
  log::Info("page {} of the title screen in a level, closed (open {}, wanted {})", page, Field<int>(flow, kFlowPage), wanted);
  wanted = -1;
  reinterpret_cast<void(__thiscall*)(void*, int)>(kWantPage)(flow, 0);
  reinterpret_cast<void(__thiscall*)(void*, int)>(kClosePages)(OpenPages(), -1);
}

TitleMenu GetTitleMenu() { return g_title; }

void SetPauseRows(std::string title, std::string back, std::vector<PauseRow> rows) {
  if (rows.empty()) {
    g_armed = -1;
    g_choice = -1;
    g_rows_open = false;
  }
  if (rows.size() != g_rows.size()) g_pause_to_top = true, g_armed = -1;
  g_pause_title = std::move(title);
  g_pause_back = std::move(back);
  g_rows = std::move(rows);
}

bool PauseRowsOpen() { return g_rows_open; }

bool PauseOpen() { return *reinterpret_cast<const int*>(kMenuDepth) != 0; }

int TakePauseChoice() { return std::exchange(g_choice, -1); }

}  // namespace potcsr::game
