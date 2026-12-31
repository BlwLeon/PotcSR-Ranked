#pragma once
#include <string>
#include <vector>

// Our entries in the menus of the game. The addresses and the way into the title menu were found by pirates-tweaks
// (https://github.com/MathiusSolis/pirates-tweaks, docs/RESEARCH.md 7.1 and 7.2), the code is our own.
namespace potcsr::game {

struct PauseRow {
  std::string text;
  std::string confirm;  // not empty: shown after the first press, the second one counts
  bool closes = true;   // the menu, and the game goes on
  bool operator==(const PauseRow&) const = default;
};

// Puts our entry into the title menu.
bool InstallMenus();
// Once per frame. The pages of the game are filled some time after its start.
void WatchMenus();
// The rows of the page behind our entry, at most kMaxTitleRows. It looks like the other pages because it is one:
// the same menu with other entries. New texts show up at once.
constexpr int kMaxTitleRows = 7;
std::vector<std::string> TitleRows();  // what they say now
void SetTitleRows(std::vector<std::string> rows);
int TakeTitleChoice();  // index of the row that was selected since the last call, or -1
bool TitleRowsOpen();
void TitleCursorToTop();
void CloseTitleRows();  // back to the entries of the game
// The title screen can still open its menu when a level is already on its way. It would stay on top of the level.
void CloseTitlePages();
struct TitleMenu {
  int shown = 0;      // how often since the start of the game
  bool open = false;
  std::string entry;  // name of the one under the cursor
};
TitleMenu GetTitleMenu();  // main thread

// The pause menu keeps its order: resume, options, then `title` in the place of the extras, then "drop out" with two players. Behind the
// title is a page with the rows and a way back. No rows: the menu of the game. Another number of rows puts the cursor on the first one.
void SetPauseRows(std::string title, std::string back, std::vector<PauseRow> rows);
bool PauseRowsOpen();
bool PauseOpen();  // the pause menu, any page
int TakePauseChoice();  // index of the row that was selected since the last call, or -1

}  // namespace potcsr::game
