#include "ui/overlay.h"

#include <windows.h>
#include <xinput.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "core/language.h"
#include "core/log.h"
#include "game/extras.h"
#include "game/game.h"
#include "game/menus.h"
#include "game/pad.h"
#include "game/watch.h"
#include "match/levels.h"
#include "ranked/session.h"
#include "steam/steam.h"
#include "ui/avatars.h"
#include "ui/canvas.h"
#include "ui/config_window.h"
#include "ui/renderer.h"
#include "ui/rules_text.h"
#include "ui/sound.h"
#include "update/update.h"

namespace potcsr::ui {
namespace {

using match::Phase;
using ranked::Time;
using ranked::View;

struct Item {
  std::string text;
  std::function<std::string()> run;
  bool closes = true;
};

// The pages with the statistics, over the title menu
struct Statistics {
  bool levels = true;  // or the last matches
  std::string summary;
  std::vector<std::vector<std::string>> rows;  // the first one has the names of the columns
};

struct Menu {
  bool open = false;
  int selected = 0;
  std::vector<std::string> items;
  std::string error;
  bool locked = false;       // the results, for a moment
  bool rows_open = false;    // our page of the title menu
  std::shared_ptr<const Statistics> statistics;  // null: closed
};
std::mutex g_mutex;
Menu g_menu;  // the main thread writes, the drawing thread reads

std::string Clock(Time t) {
  t = std::max<Time>(t, 0) / 1000;
  return std::format("{}:{:02}.{:03}", t / 60000, t / 1000 % 60, t % 1000);
}

// The table has a column for every player, the first one is ours.
constexpr float kTableEdge = 50;
float ColumnWidth(const View& v) { return v.by_points ? 240.0f : 190.0f; }
float TableWidth(const View& v) { return 640 + ColumnWidth(v) * static_cast<float>(std::max<std::size_t>(2, v.people.size())); }
float ColumnEnd(const View& v, std::size_t i) { return 590 + ColumnWidth(v) * static_cast<float>(i + 1); }

// Everything that is drawn as long as this lives is more or less visible.
class Faded {
 public:
  Faded(const Canvas& c, float alpha) : list_(c.list), first_(c.list->VtxBuffer.Size), alpha_(std::clamp(alpha, 0.0f, 1.0f)) {}
  ~Faded() {
    if (alpha_ == 1) return;
    for (int i = first_; i < list_->VtxBuffer.Size; ++i) {
      ImU32& color = list_->VtxBuffer[i].col;
      const auto alpha = static_cast<ImU32>(static_cast<float>(color >> IM_COL32_A_SHIFT) * alpha_);
      color = (color & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
    }
  }
  Faded(const Faded&) = delete;
  Faded& operator=(const Faded&) = delete;

 private:
  ImDrawList* const list_;
  const int first_;
  const float alpha_;
};

// `count`: so many of them, the last one can be there in part
void DrawRounds(const Canvas& c, const View& v, float count, float left, float y) {
  std::size_t i = 0;
  for (const auto& r : v.rounds) {
    if (static_cast<float>(i) >= count) break;
    const Faded faded(c, (count - static_cast<float>(i)) * 3);
    c.Text(left + kTableEdge, y, 28, kWhite, std::format("{}. {}", r.number, match::TitleOf(r.area)));
    if (i < v.new_best.size() && v.new_best[i]) c.Text(left + 605, y + 5, 20, kGold, Say("Bestzeit", "Best time"), 1);
    ++i;
    for (std::size_t p = 0; p < v.people.size(); ++p) {
      const auto time = r.TimeOf(v.people[p].id);
      const bool won = r.winner == v.people[p].id;
      const ImU32 color = r.winner == match::kNobody ? kGray : p == 0 ? (won ? kGreen : kRed) : won ? kWhite : kGray;
      const auto points = r.points.find(v.people[p].id);
      const bool with_points = points != r.points.end();
      c.Text(left + ColumnEnd(v, p) - (with_points ? 40 : 0), y, 28, color, time ? Clock(*time) : "-", 1);
      if (with_points) c.Text(left + ColumnEnd(v, p), y + 4, 22, points->second ? kGold : kGray, std::format("+{}", points->second), 1);
    }
    y += 38;
  }
}

// How far somebody else is: their time, or the section they are in. Can be empty.
std::string Progress(const View& v, const ranked::Person& p) {
  if (p.gone) return Say("weg", "gone");
  if (p.out) return Say("aufgegeben", "gave up");
  if (p.time) return Clock(*p.time);
  if (!p.place || v.phase != Phase::Racing) return "";
  return std::format("{} {}/{}", Say("Raum", "Room"), p.place, v.sections);
}

// Hides the game, for example the films that are being skipped.
void Cover(const Canvas& c, float alpha) { c.list->AddRectFilled({0, 0}, c.size, IM_COL32(8, 11, 18, static_cast<int>(alpha * 255))); }

void DrawTimer(const Canvas& c, const View& v) {
  const float right = c.width() - 24;
  const Time time = v.phase != Phase::Racing ? 0 : v.own_time.value_or(ranked::Now() - v.start);
  // Digits of the same width, or the clock trembles.
  const std::string text = Clock(time);
  constexpr float kHeight = 46;
  const float digit = c.Width("0", kHeight);
  float x = right;
  for (auto i = text.size(); i-- > 0;) {
    const std::string letter(1, text[i]);
    const float w = text[i] >= '0' && text[i] <= '9' ? digit : c.Width(letter, kHeight);
    c.Text(x - w / 2, 8, kHeight, v.own_time ? kGold : kWhite, letter, 0.5f);
    x -= w;
  }
  constexpr float kOthers = 250;  // below the picture of the second character and the name that the pause menu writes there
  float y = 62;
  if (v.practice) {
    c.Text(right, y, 22, kGray, Say("Üben: ", "Practice: ") + v.title, 1);
    c.Text(right, y = kOthers, 22, kWhite, Say("Raum ", "Room ") + v.practice_room, 1);
    c.Text(right, y += 26, 18, kGray, Say("F5: nächster Raum", "F5: next room"), 1);
  } else if (v.people.size() == 2) {
    c.Text(right, y, 22, kGray, std::format("{}  -  {} {} : {} {}", v.title, Say("Du", "You"), v.own_points, v.other_points, v.people[1].name), 1);
    const std::string progress = Progress(v, v.people[1]);
    if (!progress.empty()) c.Text(right, y = kOthers, 22, kWhite, v.people[1].name + ": " + progress, 1);
  } else {
    c.Text(right, y, 22, kGray, v.title, 1);
    y = kOthers - 28;
    for (std::size_t i = 0; i < v.people.size(); ++i) {
      const auto& p = v.people[i];
      const std::string progress = i || p.out ? Progress(v, p) : "", more = progress.empty() ? "" : " (" + progress + ")";
      c.Text(right, y += 28, 22, p.gone || p.out ? kGray : kWhite, std::format("{}{}  {}", i ? p.name : Say("Du", "You"), more, p.points), 1);
    }
  }
  if (v.given_up) c.Text(right, y + 34, 24, kGold, Say("Aufgegeben, die anderen spielen noch", "You gave up, the others are still playing"), 1);
}

std::string RoomText(const View& v) {
  using State = match::Room::State;
  if (v.searching_since) {
    const Time seconds = (ranked::Now() - *v.searching_since) / match::kSecond;
    return std::format("{} {}:{:02}", Say("Suche Gegner ...", "Searching ..."), seconds / 60, seconds % 60);
  }
  if (v.room == State::Closed) return v.note;
  if (v.room == State::Waiting) return v.host ? Say("Warte auf Mitspieler ...", "Waiting for players ...") : Say("Verbinde ...", "Connecting ...");
  if (v.host) return v.opponent + (v.in_room_with > 1 ? Say(" sind da", " are here") : Say(" ist da", " is here"));
  return Say("Warte auf ", "Waiting for ") + (v.people.size() > 1 ? v.people[1].name : "") + " ...";  // the host starts
}

// The search goes on while somebody practises, and there is a warning before the match takes the level away.
void DrawSearch(const Canvas& c, const View& v) {
  const float mid = c.width() / 2;
  if (!v.found_name.empty()) {
    const Faded faded(c, static_cast<float>(ranked::Now() - v.found_since) / (match::kSecond / 4));
    const Time left = std::max<Time>(0, v.found_start - ranked::Now());
    c.Plate(mid - 400, 24, 800, 124);
    c.Text(mid, 38, 44, kGold, Say("Gegner gefunden!", "Opponent found!"), 0.5f);
    c.Text(mid, 98, 30, kWhite, std::format("{} ({})   -   Start in {}", c.Fit(v.found_name, 30, 340), v.found_rating, (left + match::kSecond - 1) / match::kSecond), 0.5f);
  } else if (v.searching_since && v.phase != Phase::Idle) {
    c.Text(mid, 12, 24, kGold, RoomText(v), 0.5f);
  }
}

constexpr float kItemHeight = 52;

int CountdownNumber(const View& v) { return static_cast<int>(std::max<Time>(1, (v.start - ranked::Now() + match::kSecond - 1) / match::kSecond)); }

// Looks like the menus of the game: the row under the cursor is white and larger.
void DrawItems(const Canvas& c, const Menu& menu, float y) {
  const float mid = c.width() / 2;
  for (std::size_t i = 0; i < menu.items.size(); ++i, y += kItemHeight) {
    const bool on = static_cast<int>(i) == menu.selected && !menu.locked;
    c.Text(mid, y - (on ? 4 : 0), on ? 42.0f : 34.0f, menu.locked ? kFaded : on ? kWhite : kBlue, menu.items[i], 0.5f);
  }
  if (!menu.error.empty()) c.Text(mid, y + 12, 30, kRed, menu.error, 0.5f);
}

// While the drums play, the results come one by one.
struct Reveal {
  float rounds = 0;  // so many of them
  float title_height = 54;
  float title = 1, points = 1, menu = 1;  // how much of them can be seen. The plate comes with the menu
};

int PointsAfter(const View& v, match::PlayerId player, std::size_t rounds) {
  int points = 0;
  for (std::size_t i = 0; i < std::min(rounds, v.rounds.size()); ++i) {
    const auto& r = v.rounds[i];
    if (!v.by_points) points += r.winner == player;
    else if (const auto found = r.points.find(player); found != r.points.end()) points += found->second;
  }
  return points;
}

// `above`: in gold over the last line, can be empty
void DrawCard(const Canvas& c, const View& v, const std::string& title, ImU32 color, const std::string& below, const Menu& menu, const std::string& above = {}, const Reveal* reveal = nullptr) {
  const bool two = v.people.size() <= 2, all = !reveal || reveal->rounds >= static_cast<float>(v.rounds.size());
  const float rounds = all ? static_cast<float>(v.rounds.size()) : reveal->rounds;
  const auto points = [&](const ranked::Person& p) { return all ? p.points : PointsAfter(v, p.id, static_cast<std::size_t>(std::ceil(rounds))); };
  const float items = menu.open ? 70 + kItemHeight * static_cast<float>(menu.items.size()) : 0, head = two ? 146.0f : 220.0f;
  const float mid = c.width() / 2, width = TableWidth(v), left = mid - width / 2, height = head + 84 + 38 * static_cast<float>(v.rounds.size()) + (above.empty() ? 0 : 48) + items;
  const float top = 540 - height / 2, title_height = reveal ? reveal->title_height : 54;
  {
    const Faded faded(c, reveal ? reveal->menu : 1);
    c.Plate(left, top, width, height);
  }
  {
    const Faded faded(c, reveal ? reveal->title : 1);
    c.Text(mid, top + 49 - title_height / 2, title_height, color, title, 0.5f);
  }
  const Faded rest(c, reveal ? reveal->points : 1);
  if (two) {
    const std::string rating = v.ranked && v.people.size() == 2 ? std::format(" ({})", v.people[1].rating) : "";
    const int own = all ? v.own_points : points(v.people[0]), other = all || v.people.size() < 2 ? v.other_points : points(v.people[1]);
    c.Text(mid, top + 92, 32, kWhite, std::format("{} {} : {} {}", Say("Du", "You"), own, other, c.Fit(v.opponent, 32, 380)) + rating, 0.5f);
    if (v.in_room && v.people.size() == 2) {
      c.Picture(left + kTableEdge, top + 30, 84, v.people[0]);
      c.Picture(left + width - kTableEdge - 84, top + 30, 84, v.people[1]);
    }
  } else {
    for (std::size_t i = 0; i < v.people.size(); ++i) {
      const auto& p = v.people[i];
      const float end = left + ColumnEnd(v, i);
      c.Picture(end - 100, top + 106, 44, p);
      c.Text(end, top + 106, 44, i ? kWhite : kGold, std::to_string(points(p)), 1);
      c.Text(end, top + 162, 24, p.gone ? kGray : kWhite, c.Fit(i ? p.name : Say("Du", "You"), 24, ColumnWidth(v) - 20), 1);
    }
  }
  DrawRounds(c, v, rounds, left, top + head);
  if (!above.empty()) c.Text(mid, top + height - items - 98, 34, kGold, c.Fit(above, 34, width - 2 * kTableEdge), 0.5f);
  c.Text(mid, top + height - items - 48, 26, kGray, below, 0.5f);
  if (menu.open) {
    const Faded faded(c, reveal ? reveal->menu : 1);
    DrawItems(c, menu, top + height - items + 6);
  }
}

std::string MatchPointText(const View& v) {
  if (v.last_round) return Say("Letzte Runde", "Last round");
  return v.match_point.empty() ? "" : "Matchpoint: " + v.match_point;
}

// What the round that has just ended brought. The next level loads meanwhile.
void DrawRoundResult(const Canvas& c, const View& v) {
  const auto& r = v.rounds.back();
  const match::PlayerId self = v.people[0].id;
  const auto won = [&](match::PlayerId id) {
    const auto found = r.points.find(id);
    return found == r.points.end() ? (r.winner == id ? 1 : 0) : found->second;
  };
  auto people = v.people;
  std::erase_if(people, [&](const ranked::Person& p) { return p.gone && !r.TimeOf(p.id); });
  std::ranges::stable_sort(people, {}, [&](const ranked::Person& p) { return std::tuple(-won(p.id), !r.TimeOf(p.id), r.TimeOf(p.id).value_or(0)); });
  const auto place = 1 + std::ranges::count_if(people, [&](const ranked::Person& p) { return won(p.id) > won(self); });

  std::string title = Say("Runde verloren", "Round lost");
  ImU32 color = kRed;
  if (v.by_points) title = std::format("{} {}", Say("Platz", "Place"), place), color = place == 1 ? kGreen : kWhite;
  else if (r.winner == match::kNobody) title = Say("Gleiche Zeit, kein Punkt", "Same time, no point"), color = kWhite;
  else if (r.winner == self) title = Say("Runde gewonnen", "Round won"), color = kGreen;

  const float mid = c.width() / 2, left = mid - 520, height = 214 + 52 * static_cast<float>(people.size()), top = 440 - height / 2;
  c.Plate(left, top, 1040, height);
  c.Text(mid, top + 24, 64, color, title, 0.5f);
  c.Text(mid, top + 108, 30, kGray, std::format("{}. {}", r.number, match::TitleOf(r.area)), 0.5f);
  const auto best = people.empty() ? std::nullopt : r.TimeOf(people[0].id);
  float y = top + 176;
  for (const auto& p : people) {
    const ImU32 line = p.id == self ? kGold : kWhite;
    const auto time = r.TimeOf(p.id);
    c.Text(left + 60, y, 32, line, p.id == self ? Say("Du", "You") : c.Fit(p.name, 32, 365));
    c.Text(left + 625, y, 32, line, time ? Clock(*time) : "-", 1);
    if (time && best && *time > *best) c.Text(left + 645, y + 5, 24, kGray, "+" + Clock(*time - *best));
    if (won(p.id)) c.Text(left + 900, y + 3, 28, kGreen, std::format("+{}", won(p.id)), 1);
    c.Text(left + 980, y, 32, line, std::to_string(p.points), 1);
    y += 52;
  }
}

// With points: we have finished, the others have not.
void DrawWaiting(const Canvas& c, const View& v, const Menu& menu) {
  const float mid = c.width() / 2, left = mid - 420, height = 300 + 48 * static_cast<float>(v.people.size()), top = 400 - height / 2;
  c.Plate(left, top, 840, height);
  c.Text(mid, top + 22, 40, kWhite, v.title, 0.5f);
  c.Text(mid, top + 78, 84, kGold, Clock(v.own_time.value_or(0)), 0.5f);
  float y = top + 196;
  auto people = v.people;
  const auto rank = [](const ranked::Person& p) { return std::pair(p.gone || p.out ? 2 : p.time ? 0 : 1, p.time.value_or(0)); };
  std::ranges::stable_sort(people, {}, rank);
  for (const auto& p : people) {
    const bool own = p.id == v.people[0].id;
    const ImU32 color = own ? kGold : p.gone || p.out ? kGray : kWhite;
    c.Text(left + 60, y, 30, color, own ? Say("Du", "You") : c.Fit(p.name, 30, 360));
    c.Text(left + 780, y, 30, color, Progress(v, p), 1);
    y += 48;
  }
  if (!menu.open) c.Text(mid, y + 26, 26, kGray, Say("Warte auf die anderen ...   Menü: Escape oder B", "Waiting for the others ...   Menu: Escape or B"), 0.5f);
}

void DrawPractice(const Canvas& c, const View& v, const Menu& menu) {
  const float mid = c.width() / 2, items = kItemHeight * static_cast<float>(menu.items.size()), height = 330 + items, top = 540 - height / 2;
  const Time time = v.own_time.value_or(0);
  c.Plate(mid - 480, top, 960, height);
  c.Text(mid, top + 24, 40, kWhite, v.title, 0.5f);
  c.Text(mid, top + 84, 84, kGold, Clock(time), 0.5f);
  const bool new_best = v.practice_best && time <= *v.practice_best;
  if (!v.practice_from.empty()) c.Text(mid, top + 192, 28, kGray, Say("Ab Raum ", "From room ") + v.practice_from, 0.5f);
  else c.Text(mid, top + 192, 28, new_best ? kGreen : kGray, new_best ? Say("Deine beste Übungszeit heute", "Your best practice time today") : Say("Beste Übungszeit heute: ", "Best practice time today: ") + Clock(v.practice_best.value_or(0)), 0.5f);
  c.Text(mid, top + 230, 28, kGray, v.best ? Say("Bestzeit im Match: ", "Best time in a match: ") + Clock(*v.best) : Say("Noch keine Zeit aus einem Match", "No time from a match yet"), 0.5f);
  DrawItems(c, menu, top + 296);
}

void DrawStatistics(const Canvas& c, const Statistics& s, const Menu& menu) {
  const float mid = c.width() / 2;
  c.Text(mid, 28, 54, kGold, s.levels ? Say("Bestzeiten", "Best times") : Say("Letzte Matches", "Last matches"), 0.5f);
  c.Text(mid, 100, 26, kGray, s.summary, 0.5f);
  // Where the columns end, the first one begins on the left.
  constexpr float kLevelEnds[] = {-680, 90, 290, 480, 680}, kMatchEnds[] = {-680, -50, 165, 365, 680};
  const auto& ends = s.levels ? kLevelEnds : kMatchEnds;
  float y = 146;
  for (std::size_t row = 0; row < s.rows.size(); ++row, y += 36) {
    for (std::size_t column = 0; column < s.rows[row].size(); ++column) {
      const ImU32 color = row == 0 ? kBlue : column == 0 ? kWhite : column == 1 ? kGold : kGray;
      c.Text(mid + ends[column], y, 26, color, column ? s.rows[row][column] : c.Fit(s.rows[row][column], 26, s.levels ? 560.0f : 400.0f), column ? 1.0f : 0.0f);
    }
  }
  DrawItems(c, menu, 940);
}

// `part`: how much of the change is shown, up to 1
std::string RatingText(const View& v, double part = 1) {
  if (!v.new_rating) return std::format("{} {}", Say("Ohne Wertung, du bleibst bei", "Not rated, you stay at"), v.own_rating);
  const int change = static_cast<int>(std::lround((*v.new_rating - v.own_rating) * part));
  return std::format("{} {} ({:+})", Say("Wertung", "Rating"), v.own_rating + change, change);
}

double SinceEnd(const View& v) { return static_cast<double>(ranked::Now() - v.decided) / match::kSecond; }

// Along the drums, see sound.h. Everybody sees it by themselves, nothing waits for it.
void DrawMatchResult(const Canvas& c, const View& v, const Menu& menu) {
  const double time = SinceEnd(v);
  const auto part = [&](double from, double seconds) { return static_cast<float>(std::clamp((time - from) / seconds, 0.0, 1.0)); };
  const auto jump = [&](double beat, float by) { const float left = time < beat ? 0 : 1 - part(beat, 0.35); return 54 + by * left * left; };
  Reveal reveal{.title = part(kFirstBeat, 0.08), .points = part(kRoll, 0.3), .menu = part(kMatchEnd - 0.4, 0.4)};
  if (time < kLastBeat) {
    reveal.rounds = part(kRoll, kLastBeat - 0.35 - kRoll) * static_cast<float>(v.rounds.size() - 1);  // the last one decides, it comes with the result
    reveal.title_height = jump(kFirstBeat, 14);
    return DrawCard(c, v, Say("Matchende", "Match over"), kWhite, "", menu, {}, &reveal);
  }
  reveal.rounds = static_cast<float>(v.rounds.size());
  reveal.title_height = jump(kLastBeat, 46);
  const std::string below = v.ranked ? RatingText(v, part(kRating, 1.2)) : v.note;
  DrawCard(c, v, v.won ? Say("Gewonnen!", "Victory!") : Say("Verloren", "Defeat"), v.won ? kGreen : kRed, time < kRating && v.ranked ? "" : below, menu, {}, &reveal);
}

// Everybody in the room, in the corner that the title menu leaves free. Returns where there is space again.
float DrawLobby(const Canvas& c, const View& v) {
  constexpr float kEdge = 72, kStep = 150, kTop = 944;
  float x = 60;
  const std::size_t places = v.ranked ? 2 : static_cast<std::size_t>(match::kMaxPlayers);
  for (std::size_t i = 0; i < std::max(places, v.people.size()); ++i, x += kStep) {
    if (i >= v.people.size()) {
      c.Plate(x, kTop, kEdge, kEdge, IM_COL32(12, 16, 26, 170));
      continue;
    }
    c.Picture(x, kTop, kEdge, v.people[i]);
    c.Text(x + kEdge / 2, kTop + kEdge + 8, 22, i ? kWhite : kGold, c.Fit(v.people[i].name, 22, kStep - 8), 0.5f);
  }
  return x;
}

enum class Screen { Title, Statistics, RoundResult, Loading, Ready, Countdown, Racing, Restarting, Waiting, MatchResult, Aborted };

constexpr Time kShowRound = 3 * match::kSecond;  // loading takes longer than that

Screen ScreenOf(const View& v, const Menu& menu) {
  switch (v.phase) {
    case Phase::Idle: return menu.statistics ? Screen::Statistics : Screen::Title;
    case Phase::Loading: return !v.practice && !v.rounds.empty() && !v.people.empty() && ranked::Now() - v.decided < kShowRound ? Screen::RoundResult : Screen::Loading;
    case Phase::Ready: return Screen::Ready;
    case Phase::Countdown: return Screen::Countdown;
    case Phase::Racing: return v.by_points && v.own_time ? Screen::Waiting : v.restarting ? Screen::Restarting : Screen::Racing;
    case Phase::MatchResult: return Screen::MatchResult;
    case Phase::Aborted: return Screen::Aborted;
  }
  return Screen::Title;
}

// Nothing of the game can be seen behind it. Before the start nobody may see more than the others.
bool Covers(Screen screen, const View& v) {
  if (screen == Screen::MatchResult && !v.practice && SinceEnd(v) < kMatchEnd) return true;
  if (screen == Screen::Title || screen == Screen::MatchResult || screen == Screen::Aborted) return v.to_title;
  return screen != Screen::Racing;
}

std::string UpdateText(const update::Status& status) {
  using update::State;
  if (status.state == State::Available) return Say("Update installieren: ", "Install update: ") + status.version;
  if (status.state == State::Loading) return std::format("{} {} %", Say("Lade Update ...", "Loading update ..."), status.percent);
  return Say("Update fertig, bitte das Spiel neu starten", "Update installed, please restart the game");
}

void Paint(const Canvas& c, Screen screen, const View& v, const Menu& menu) {
  const float mid = c.width() / 2;
  switch (screen) {
    case Screen::Title:
      if (!menu.error.empty()) c.Text(mid, 985, 36, kRed, menu.error, 0.5f);
      if (!v.to_title && update::Blocks()) {
        const auto status = update::Now();
        c.Text(mid, 24, 32, kGold, status.state == update::State::Available ? Say("Update verfügbar: ", "Update available: ") + status.version : UpdateText(status), 0.5f);
        c.Text(mid, 66, 24, status.error.empty() ? kGray : kRed, status.error.empty() ? Say("Matches gegen andere gehen erst danach wieder", "You need it to play with others") : status.error, 0.5f);
      }
      if (v.in_room || v.searching_since) {  // in the corner that the title menu leaves free
        const bool lobby = !v.searching_since && !v.people.empty() && v.room != match::Room::State::Closed;
        const float x = lobby ? DrawLobby(c, v) : 50;
        if (!menu.rows_open) c.Text(x, 962, 32, kGold, RoomText(v));  // for example after an invitation
      }
      return;
    case Screen::Statistics:
      if (menu.statistics) DrawStatistics(c, *menu.statistics, menu);
      return;
    case Screen::RoundResult:
      DrawRoundResult(c, v);
      break;
    case Screen::Loading:
      if (v.practice) {
        c.Text(mid, 420, 64, kWhite, v.title, 0.5f);
        c.Text(mid, 520, 32, kGray, v.best ? Say("Bestzeit im Match: ", "Best time in a match: ") + Clock(*v.best) : "", 0.5f);
        break;
      }
      DrawCard(c, v, std::format("{} {}", Say("Runde", "Round"), v.round), kGold, Say("Nächstes Level: ", "Next level: ") + v.title + (v.best ? Say("   Bestzeit: ", "   Best time: ") + Clock(*v.best) : ""), {}, MatchPointText(v));
      break;
    case Screen::Ready:
      DrawTimer(c, v);
      c.Text(mid, 470, 48, kWhite, v.people.size() == 2 ? Say("Warte auf ", "Waiting for ") + v.people[1].name + " ..." : Say("Warte auf die anderen ...", "Waiting for the others ..."), 0.5f);
      break;
    case Screen::Countdown: {
      DrawTimer(c, v);
      c.Text(mid, 200, 40, kGold, MatchPointText(v), 0.5f);
      c.Text(mid, 290, 64, kWhite, v.title, 0.5f);
      c.Text(mid, 380, 200, kGold, std::format("{}", CountdownNumber(v)), 0.5f);
      if (!v.hint.empty()) c.Text(mid, 660, 34, kRed, v.hint, 0.5f);
      break;
    }
    case Screen::Waiting:
      DrawWaiting(c, v, menu);
      break;
    case Screen::Restarting:
      c.Text(mid, 500, 48, kWhite, Say("Level startet neu ...", "Restarting the level ..."), 0.5f);
      DrawTimer(c, v);
      break;
    case Screen::Racing: {
      DrawTimer(c, v);
      constexpr float kGo = 0.7f, kFade = 0.25f;
      const float left = kGo - static_cast<float>(ranked::Now() - v.start) / match::kSecond;
      if (left <= 0) break;
      const Faded faded(c, left / kFade);
      c.Text(mid, 380, 200, kGreen, Say("LOS!", "GO!"), 0.5f);
      break;
    }
    case Screen::MatchResult:
      if (v.practice) DrawPractice(c, v, menu);
      else DrawMatchResult(c, v, menu);
      return;
    case Screen::Aborted:
      if (v.new_rating && *v.new_rating > v.own_rating) return DrawCard(c, v, Say("Gewonnen!", "Victory!"), kGreen, v.reason + ".  " + RatingText(v), menu);
      DrawCard(c, v, Say("Match abgebrochen", "Match canceled"), kRed, v.reason + (v.ranked ? ".  " + RatingText(v) : ""), menu);
      return;
  }
  if (menu.open) {  // while loading or waiting, the picture is covered
    if (!v.can_end_round) c.Text(mid, 660, 40, kGold, v.practice ? Say("Üben beenden?", "Stop practicing?") : v.ranked ? Say("Match verlassen? Das zählt als Niederlage.", "Leave the match? It counts as a defeat.") : Say("Match verlassen?", "Leave the match?"), 0.5f);
    DrawItems(c, menu, 730);
  }
}

struct Shown {
  Screen screen = Screen::Title;
  View view;
  Menu menu;
};

// One screen fades into the next one. Only the start is a hard cut: everybody sees the level from the first moment.
void DrawGame() {
  constexpr double kFade = 0.3;
  static Shown now, before;
  static double changed = -1, last = 0;
  static float cover = 0;
  const Canvas c;
  Shown next{.view = ranked::GetView()};
  {
    const std::lock_guard lock(g_mutex);
    next.menu = g_menu;
  }
  next.screen = ScreenOf(next.view, next.menu);
  if (next.screen != now.screen) {
    before = std::move(now);
    changed = next.screen == Screen::Racing ? -1 : game::Now();
  }
  now = std::move(next);
  const auto part = changed < 0 ? 1.0f : static_cast<float>(std::min(1.0, (game::Now() - changed) / kFade));
  const bool covers = Covers(now.screen, now.view), at_once = now.screen == Screen::Racing || now.screen == Screen::Ready || now.screen == Screen::Countdown;
  const auto step = at_once ? 1.0f : static_cast<float>((game::Now() - std::exchange(last, game::Now())) / kFade);
  cover = std::clamp(cover + (covers ? step : -step), 0.0f, 1.0f);
  if (cover > 0) Cover(c, cover);
  if (part < 1) {
    const Faded faded(c, 1 - part);
    Paint(c, before.screen, before.view, before.menu);
  }
  const Faded faded(c, part);
  Paint(c, now.screen, now.view, now.menu);
}

// What the menu knows of Steam, main thread only. Asked once per second.
struct People {
  std::vector<steam::Friend> online, hosting;
  std::map<steam::UserId, double> invited;  // and when
} g_people;
bool g_with_friends = false;  // the page with the rooms of friends is open
bool g_inviting = false;      // the one with all friends who are online
std::size_t g_first_friend = 0;

void RefreshPeople() {
  static double next = 0;
  if (game::Now() < next) return;
  next = game::Now() + 1;
  g_people.hosting = steam::HostingFriends();
  g_people.online = steam::OnlineFriends();
}

enum class StatisticsPage { None, Levels, Matches } g_statistics = StatisticsPage::None;

// "3 : 1", with several opponents "3 : 1 : 0"
std::string Score(const stats::PlayedMatch& m) {
  std::string score = std::to_string(m.own_points);
  for (const int points : m.all_other_points.empty() ? std::vector{m.other_points} : m.all_other_points) score += std::format(" : {}", points);
  return score;
}

std::string Date(std::int64_t when) {
  const std::time_t time = when;
  std::tm local{};
  localtime_s(&local, &time);
  const int day = local.tm_mday, month = local.tm_mon + 1, year = local.tm_year + 1900;
  return (German() ? std::format("{:02}.{:02}.{}", day, month, year) : std::format("{}-{:02}-{:02}", year, month, day)) + std::format(" {:02}:{:02}", local.tm_hour, local.tm_min);
}

Statistics MakeStatistics(bool of_levels) {
  const auto& history = ranked::GetHistory();
  const auto& matches = history.matches();
  Statistics s{.levels = of_levels};
  int against_friends = 0, won = 0;
  for (const auto& m : matches) {
    if (m.practice || m.ranked || !m.finished) continue;
    ++against_friends;
    won += m.own_points > m.other_points;
  }
  s.summary = against_friends ? Say(std::format("{} von {} Matches gegen Freunde gewonnen", won, against_friends), std::format("{} of {} matches against friends won", won, against_friends))
                              : Say("Noch kein Match gegen Freunde beendet", "No finished matches against friends yet");
  s.summary = std::format("{} {}   -   ", Say("Wertung", "Rating"), history.Rating()) + s.summary;
  if (of_levels) {
    const auto time = [](const std::optional<Time>& t) { return t ? Clock(*t) : std::string("-"); };
    s.rows.push_back({"Level", Say("Bestzeit", "Best time"), Say("ohne Laden", "w/o loads"), Say("Schnitt", "Average"), Say("gewonnen", "won")});
    for (const auto& l : history.Levels()) {
      s.rows.push_back({match::TitleOf(l.area), time(l.best), time(l.best_without_loading), time(l.average), l.played ? std::format("{} / {}", l.won, l.played) : "-"});
    }
    return s;
  }
  constexpr std::size_t kShown = 20;
  s.rows.push_back({Say("Gegner", "Opponent"), Say("Ergebnis", "Result"), "", Say("Wertung", "Rating"), Say("Ende", "End")});
  for (std::size_t i = 0; i < std::min(kShown, matches.size()); ++i) {
    const auto& m = matches[matches.size() - 1 - i];
    s.rows.push_back({m.practice ? Say("Übungsgegner", "Practice opponent") : m.opponent, Score(m), m.finished ? "" : Say("abgebrochen", "canceled"), m.ranked ? std::format("{} ({:+})", m.rating, m.rating - m.rating_before) : "", Date(m.when)});
  }
  return s;
}

std::vector<Item> StatisticsRows() {
  const bool levels = g_statistics == StatisticsPage::Levels;
  return {{levels ? Say("Letzte Matches", "Last matches") : Say("Bestzeiten", "Best times"), [levels] { g_statistics = levels ? StatisticsPage::Matches : StatisticsPage::Levels; return std::string{}; }, false},
          {Say("Zurück", "Back"), [] { g_statistics = StatisticsPage::None; return std::string{}; }}};
}

bool g_kicking = false;  // the page with the players of our room

std::vector<Item> KickRows(const View& v) {
  std::vector<Item> items;
  for (std::size_t i = 1; i < v.people.size(); ++i) {
    if (!v.people[i].gone) items.push_back({Say("", "Kick ") + v.people[i].name + Say(" kicken", ""), [id = v.people[i].id] { g_kicking = false; return ranked::Kick(id); }, false});
  }
  items.push_back({Say("Zurück", "Back"), [] { g_kicking = false; return std::string{}; }, false});
  return items;
}

std::vector<Item> FriendRows() {
  constexpr std::size_t kPerPage = 3;
  const auto& all = g_people.online;
  if (g_first_friend >= all.size()) g_first_friend = 0;
  std::vector<Item> items;
  for (std::size_t i = g_first_friend; i < std::min(all.size(), g_first_friend + kPerPage); ++i) {
    const auto invited = g_people.invited.find(all[i].id);
    const bool just = invited != g_people.invited.end() && game::Now() - invited->second < 10;
    items.push_back({all[i].name + (just ? Say(" (eingeladen)", " (invited)") : all[i].plays ? Say(" (spielt gerade)", " (in the game)") : ""), [id = all[i].id, just] {
      if (just) return std::string{};
      if (!steam::Invite(id)) return std::string{Say("Steam hat die Einladung abgelehnt", "Steam refused the invitation")};
      g_people.invited[id] = game::Now();
      return std::string{};
    }, false});
  }
  if (all.empty()) items.push_back({Say("Kein Freund ist online", "No friends online"), [] { return std::string{}; }, false});
  if (all.size() > kPerPage) items.push_back({Say("Weitere Freunde", "More friends"), [] { g_first_friend += kPerPage; return std::string{}; }, false});
  items.push_back({Say("Zurück", "Back"), [] { g_inviting = false; return std::string{}; }, false});
  return items;
}

// Levels to practise: first the films, then the levels of one.
enum PracticePage { kPracticeClosed = -2, kPracticeFilms = -1 };  // or the number of the film
int g_practice = kPracticeClosed;

std::string OpenPractice(int page) {
  g_practice = page;
  game::TitleCursorToTop();
  return {};
}

std::vector<Item> PracticeRows(bool with_match) {
  std::vector<Item> items;
  if (g_practice >= 0) {
    for (int i = 0; i < match::kLevelsPerFilm; ++i) {
      const auto& level = match::AllLevels()[static_cast<std::size_t>(g_practice * match::kLevelsPerFilm + i)];
      items.push_back({level.title, [area = level.area] { return ranked::StartPractice(area); }});
    }
    items.push_back({Say("Zurück", "Back"), [] { return OpenPractice(kPracticeFilms); }, false});
    return items;
  }
  for (int film = 0; film < match::kFilms; ++film) items.push_back({match::FilmTitle(film), [film] { return OpenPractice(film); }, false});
  if (with_match) items.push_back({Say("Übungsmatch", "Practice match"), [] { return ranked::StartSolo({}, {}, std::nullopt); }});
  items.push_back({Say("Zurück", "Back"), [] { return OpenPractice(kPracticeClosed); }, false});
  return items;
}

std::vector<Item> ItemsFor(const View& v) {
  using State = match::Room::State;
  const auto nothing = [] { return std::string{}; };
  const auto solo = [] { return ranked::StartSolo({}, {}, std::nullopt); };
  const auto leave = [] { return ranked::Leave(); };
  const auto search = [] { return ranked::StartQueue(); };
  const auto start = [] { return ranked::StartMatch({}, std::nullopt); };
  const Item config{"Config", [] { OpenConfig(true); return std::string{}; }, false};
  const Item rules{(v.host ? Say("Regeln: ", "Rules: ") : Say("Regeln ansehen: ", "See rules: ")) + RulesText(v.rules), [] { OpenConfig(true, true); return std::string{}; }, false};
  const Item kick{Say("Spieler kicken", "Kick a player"), [] { g_kicking = true; return std::string{}; }, false};
  if (!v.can_kick || (v.phase != Phase::Idle && v.phase != Phase::MatchResult && v.phase != Phase::Aborted)) g_kicking = false;
  else if (g_kicking) return KickRows(v);
  const Item practise{Say("Üben", "Practice"), [] { return OpenPractice(kPracticeFilms); }, false};
  const Item to_title{Say("Zum Hauptmenü", "Main menu"), leave};
  switch (v.phase) {
    case Phase::Idle: {
      if (g_statistics != StatisticsPage::None) return StatisticsRows();
      if (g_inviting && v.can_invite) return FriendRows();
      g_inviting = false;
      if (g_practice != kPracticeClosed && (!v.in_room || v.searching_since)) return PracticeRows(true);
      if (v.searching_since) {
        return {{RoomText(v), nothing, false}, practise, config, {Say("Suche abbrechen", "Stop searching"), [] { ranked::StopQueue(); return std::string{}; }, false}};
      }
      if (!v.in_room && g_with_friends && steam::Available()) {
        std::vector<Item> items;
        for (const auto& f : g_people.hosting) {
          if (items.size() < 2) items.push_back({Say("Bei ", "Join ") + f.name + Say(" mitspielen", ""), [id = f.id] { return ranked::JoinSteamRoom(id); }, false});
        }
        items.insert(items.end(), {{Say("Raum für Freunde öffnen", "Open a room for friends"), [] { return ranked::HostSteamRoom(); }, false},
                                   {Say("Zurück", "Back"), [] { g_with_friends = false; return std::string{}; }, false}});
        return items;
      }
      if (!v.in_room) {
        std::vector<Item> items;
        if (update::Blocks()) {
          items.push_back({UpdateText(update::Now()), [] { update::Download(); return std::string{}; }, false});
        } else if (steam::Available()) {
          items.push_back({Say("Ranked Match suchen", "Find ranked match"), search, false});
          items.push_back({g_people.hosting.empty() ? Say("Gegen Freunde", "Play with friends") : Say("Gegen Freunde (Raum offen)", "Play with friends (room open)"), [] { g_with_friends = true; return std::string{}; }, false});
        }
        items.insert(items.end(), {practise, {Say("Statistik", "Statistics"), [] { g_statistics = StatisticsPage::Levels; return std::string{}; }, false}});
        items.push_back(config);
        items.push_back({Say("Zurück", "Back"), nothing});
        return items;
      }
      std::vector<Item> items{{RoomText(v), nothing, false}};
      if (v.room == State::Lobby && v.host) {
        items = {{v.in_room_with > 1 ? std::format("{} ({} {})", Say("Match starten", "Start match"), v.in_room_with + 1, Say("Spieler", "players"))
                                     : Say("Match gegen " + v.opponent + " starten", "Start match against " + v.opponent), start}};
      }
      if (v.can_invite) items.push_back({Say("Freunde einladen", "Invite friends"), [] { g_inviting = true; g_first_friend = 0; return std::string{}; }, false});
      items.push_back(rules);
      if (v.can_kick) items.push_back(kick);
      items.push_back({Say("Raum verlassen", "Leave room"), leave, false});
      return items;
    }
    case Phase::MatchResult:
    case Phase::Aborted:
      if (v.practice) {
        if (g_practice != kPracticeClosed) return PracticeRows(false);
        return {{Say("Nochmal", "Again"), [] { return ranked::RestartLevel(); }}, {Say("Anderes Level", "Another level"), [] { return OpenPractice(kPracticeFilms); }, false}, to_title};
      }
      if (v.ranked) return {{Say("Nächstes Match suchen", "Find next match"), search}, to_title};
      if (!v.in_room) return {{Say("Revanche", "Rematch"), solo}, to_title};
      if (!v.in_room_with) return {to_title};
      // It begins when all of them want it.
      {
        std::vector<Item> items{{v.own_rematch      ? Say("Warte auf ", "Waiting for ") + v.not_ready + " ..."
                                 : !v.ready.empty() ? Say("Revanche (", "Rematch (") + v.ready + (v.not_ready.empty() ? Say(" bereit)", " ready)") : Say(" schon bereit)", " already ready)"))
                                                    : Say("Revanche", "Rematch"),
                                 [] { return ranked::Rematch(); }, false}, rules};
        if (v.can_kick) items.push_back(kick);
        items.push_back(to_title);
        return items;
      }
    default: {
      std::vector<Item> items{{Say("Weiter", "Continue"), nothing}};
      if (v.can_end_round) items.push_back({Say("Runde für alle beenden", "End the round for everybody"), [] { return ranked::EndRound(); }});
      items.push_back({v.practice ? Say("Üben beenden", "Stop practicing") : Say("Match verlassen", "Leave match"), leave});
      return items;
    }
  }
}

// Whoever still presses A from the last round would be in the next search without having seen the results.
class ResultLock {
  static constexpr double kShow = 2.5, kQuiet = 0.7;

 public:
  void Begin(double show = kShow) { until_ = game::Now() + show; }
  bool Locked(bool pressed) {
    if (game::Now() < until_ && pressed) until_ = std::max(until_, game::Now() + kQuiet);
    return game::Now() < until_;
  }

 private:
  double until_ = 0;
};

enum Key : unsigned { kUp = 2, kDown = 4, kAccept = 8, kBack = 16 };

unsigned ReadKeys() {
  unsigned keys = 0;
  if (game::InFront()) {
    const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    if (down(VK_UP)) keys |= kUp;
    if (down(VK_DOWN)) keys |= kDown;
    if (down(VK_RETURN)) keys |= kAccept;
    if (down(VK_ESCAPE) || down(VK_BACK)) keys |= kBack;  // the game uses the second one
  }
  const unsigned pad = game::PadButtons();
  if (pad & XINPUT_GAMEPAD_DPAD_UP) keys |= kUp;
  if (pad & XINPUT_GAMEPAD_DPAD_DOWN) keys |= kDown;
  if (pad & XINPUT_GAMEPAD_A) keys |= kAccept;
  if (pad & XINPUT_GAMEPAD_B) keys |= kBack;
  return keys;
}

// What has changed since the last frame, and can be heard. Called by the main thread.
void PlaySounds(const View& v) {
  static View before;
  static int number = 0;
  // The level that is over still plays its music and what belongs to its end.
  const bool over = v.phase == Phase::MatchResult ? SinceEnd(v) < kMatchEnd : v.phase == Phase::Loading ? !v.rounds.empty() : v.phase == Phase::Racing && v.own_time;
  MuteGame(over && !v.practice);
  TickSounds();
  if (!v.found_name.empty() && before.found_name.empty()) Play(Cue::Found), BlinkInTaskBar();
  const int count = v.phase == Phase::Countdown ? CountdownNumber(v) : 0;
  if (count && count != number) Play(Cue::Tick);
  number = count;
  if (v.phase == Phase::Racing && before.phase == Phase::Countdown) Play(Cue::Go);
  if (!v.practice && v.decided && v.decided != before.decided) Play(v.phase == Phase::MatchResult ? Cue::MatchEnd : Cue::RoundEnd);
  before = v;
}

}  // namespace

void DrawAll() {
  DrawGame();
  DrawSearch(Canvas(), ranked::GetView());
  DrawConfig();
}

void Install() { log::Info("overlay: {}", InstallRenderer(DrawAll) ? "ready" : "FAILED"); }

void Tick() {
  static unsigned before = 0;
  static bool blocked = false;
  const unsigned keys = ReadKeys(), pressed = keys & ~before;
  before = keys;
  // The film at every start of the game: with Enter, too, and without asking twice.
  if ((pressed & (kAccept | kBack)) && game::ReadState().section == "1-MainIntro") game::SkipFilm();
  static bool room_before = false;
  const bool room = game::InFront() && (GetAsyncKeyState(VK_F5) & 0x8000);
  if (room && !room_before && !game::PauseOpen()) ranked::SwitchRoom(GetAsyncKeyState(VK_SHIFT) & 0x8000);
  room_before = room;
  Menu menu;
  {
    const std::lock_guard lock(g_mutex);
    menu = g_menu;
  }
  const View view = ranked::GetView();
  if (view.phase == Phase::Idle) RefreshPeople();
  else g_statistics = StatisticsPage::None;  // the host has started
  if (view.in_room) {
    for (const auto& person : view.people) WantAvatar(person.steam);
  }
  PlaySounds(view);
  const auto items = ItemsFor(view);
  const bool over = view.phase == Phase::MatchResult || view.phase == Phase::Aborted;
  static Phase phase_before = Phase::Idle;
  static ResultLock results;
  if (view.phase != phase_before) {
    menu = {.open = over};
    if (view.practice) results.Begin(0.7);
    else if (view.phase == Phase::MatchResult) results.Begin(kMatchEnd);
    else results.Begin();
    g_practice = kPracticeClosed;
  }
  menu.locked = over && results.Locked(pressed != 0);
  phase_before = view.phase;
  if (view.phase == Phase::Idle && g_statistics == StatisticsPage::None) {  // the rows are a page of the title menu
    if (!game::TitleRowsOpen()) {
      menu.error.clear();
      g_inviting = g_with_friends = g_kicking = false;
      g_practice = kPracticeClosed;
    }
    static std::vector<Item> shown;  // what the player chose from, the friends can have changed since
    if (const int choice = game::TakeTitleChoice(); choice >= 0 && choice < static_cast<int>(shown.size())) {
      const Item item = shown[static_cast<std::size_t>(choice)];
      menu.error = item.run();
      if (item.closes && menu.error.empty()) game::CloseTitleRows();
    }
    if (g_statistics != StatisticsPage::None) menu = {.open = true, .statistics = std::make_shared<Statistics>(MakeStatistics(true))};
    else if (ranked::GetView().phase == Phase::Idle) {
      shown = ItemsFor(ranked::GetView());
      std::vector<std::string> rows;
      for (const auto& item : shown) rows.push_back(item.text);
      game::SetTitleRows(std::move(rows));
    }
  } else if (menu.open && !menu.locked && !ConfigOpen()) {
    const int count = static_cast<int>(items.size());
    menu.selected = std::min(menu.selected, count - 1);  // the rows change when the other one leaves
    if (pressed & kUp) menu.selected = (menu.selected + count - 1) % count;
    if (pressed & kDown) menu.selected = (menu.selected + 1) % count;
    if (pressed & kAccept) {
      const Item& item = items[static_cast<std::size_t>(menu.selected)];
      const int page = g_practice;
      menu.error = item.run();
      if (g_practice != page) menu.selected = 0;
      if (item.closes) menu.open = !menu.error.empty();
      if (menu.statistics && g_statistics != StatisticsPage::None) menu.statistics = std::make_shared<Statistics>(MakeStatistics(g_statistics == StatisticsPage::Levels));
    } else if ((pressed & kBack) && !over) {
      menu.open = false;
      g_statistics = StatisticsPage::None;
    }
    if (g_statistics == StatisticsPage::None) menu.statistics.reset();
  } else if (!menu.open && (pressed & kBack) && ranked::BlocksInput()) {
    menu = {.open = true};  // while loading or waiting the game has no pause menu
  }
  if (menu.open || game::TitleRowsOpen() || ConfigOpen()) game::HoldTrailer();  // people may stay in our menu for long
  // Until the buttons are up again, or the game would see the last press.
  if (menu.open) blocked = true;
  else if (!keys) blocked = false;
  const bool config = TickConfig(over || (view.phase == Phase::Idle && game::GetTitleMenu().open));
  game::BlockInput(blocked || config || ranked::BlocksInput());
  menu.rows_open = game::TitleRowsOpen();
  menu.items.clear();
  for (const auto& item : ItemsFor(ranked::GetView())) menu.items.push_back(item.text);
  const std::lock_guard lock(g_mutex);
  g_menu = std::move(menu);
}

}  // namespace potcsr::ui
