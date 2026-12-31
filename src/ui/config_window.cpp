#include "ui/config_window.h"

#include <windows.h>
#include <xinput.h>

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>

#include "config/config.h"
#include "core/language.h"
#include "game/extras.h"
#include "game/pad.h"
#include "game/watch.h"
#include "match/levels.h"
#include "ranked/session.h"
#include "ui/canvas.h"
#include "ui/rules_text.h"
#include "ui/sound.h"
#include "update/update.h"

namespace potcsr::ui {
namespace {

using config::VSync;

std::atomic<bool> g_open = false;
std::atomic<bool> g_show_room = false;  // that tab comes to the front
std::string g_fall_rescue;  // its name in the language of the game, written before the window opens

struct Pretended {
  float x = 0, y = 0;
  bool down = false;
};
std::mutex g_mutex;
std::optional<Pretended> g_pretended;

// The part of the screen with the picture, if the game is in front.
std::optional<RECT> Picture() {
  RECT area{};
  const HWND window = GetForegroundWindow();
  if (!game::InFront() || !GetClientRect(window, &area) || area.right <= 0 || area.bottom <= 0) return std::nullopt;
  MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&area), 2);
  return area;
}

// The game leaves the pointer of Windows alone, it only hides it.
void ReadInput() {
  auto& io = ImGui::GetIO();
  static ImVec2 pointer;
  bool down = false;
  POINT at{};
  if (const auto picture = Picture(); picture && GetCursorPos(&at)) {
    pointer.x = static_cast<float>(at.x - picture->left) * io.DisplaySize.x / static_cast<float>(picture->right - picture->left);
    pointer.y = static_cast<float>(at.y - picture->top) * io.DisplaySize.y / static_cast<float>(picture->bottom - picture->top);
    down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
  }
  {
    const std::lock_guard lock(g_mutex);
    if (g_pretended) pointer = {g_pretended->x * io.DisplaySize.x, g_pretended->y * io.DisplaySize.y}, down = g_pretended->down;
  }
  io.AddMousePosEvent(pointer.x, pointer.y);
  io.AddMouseButtonEvent(0, down);

  const bool front = game::InFront();
  const auto key = [&](ImGuiKey to, int from) { io.AddKeyEvent(to, front && (GetAsyncKeyState(from) & 0x8000) != 0); };
  key(ImGuiKey_UpArrow, VK_UP), key(ImGuiKey_DownArrow, VK_DOWN), key(ImGuiKey_LeftArrow, VK_LEFT), key(ImGuiKey_RightArrow, VK_RIGHT);
  key(ImGuiKey_Space, VK_SPACE), key(ImGuiKey_Enter, VK_RETURN), key(ImGuiKey_Tab, VK_TAB);
  const unsigned pad = game::PadButtons();
  const auto button = [&](ImGuiKey to, unsigned from) { io.AddKeyEvent(to, (pad & from) != 0); };
  button(ImGuiKey_GamepadDpadUp, XINPUT_GAMEPAD_DPAD_UP), button(ImGuiKey_GamepadDpadDown, XINPUT_GAMEPAD_DPAD_DOWN);
  button(ImGuiKey_GamepadDpadLeft, XINPUT_GAMEPAD_DPAD_LEFT), button(ImGuiKey_GamepadDpadRight, XINPUT_GAMEPAD_DPAD_RIGHT);
  button(ImGuiKey_GamepadFaceDown, XINPUT_GAMEPAD_A);
}

std::string DeviceName(int device) {
  if (device == config::kAutomatic) return Say("Automatisch", "Automatic");
  if (device == config::kKeyboard) return Say("Tastatur", "Keyboard");
  return "Controller " + std::to_string(device + 1);
}

void ChooseDevice(const char* id, const char* title, int& device) {
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(title);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
  if (!ImGui::BeginCombo(id, DeviceName(device).c_str())) return;
  for (const int each : {config::kAutomatic, 0, 1, 2, 3, config::kKeyboard}) {
    const bool there = each < 0 || each >= config::kKeyboard || game::PadConnected(each);
    const std::string name = DeviceName(each) + (there ? "" : Say(" (nicht verbunden)", " (not connected)"));
    if (ImGui::Selectable(name.c_str(), each == device)) device = each;
  }
  ImGui::EndCombo();
}

enum class Column { None, Players, VSync, FallRescue };

// The cells of one row. Returns the one that was used.
Column LevelCells(config::Level& level, bool mixed_players, bool mixed_vsync, bool mixed_rescue) {
  const auto check = [](const char* id, bool& value, bool mixed) {
    ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
    const bool changed = ImGui::Checkbox(id, &value);
    ImGui::PopItemFlag();
    return changed;
  };
  ImGui::TableNextColumn();
  Column used = Column::None;
  if (check("##players", level.two_players, mixed_players)) used = Column::Players;
  ImGui::TableNextColumn();
  const std::pair<VSync, const char*> choices[] = {{VSync::On, Say("An (60)", "On (60)")}, {VSync::Half, "30 FPS"}, {VSync::Off, Say("Aus", "Off")}};
  for (const auto& [value, name] : choices) {
    if (value != VSync::On) ImGui::SameLine();
    if (ImGui::RadioButton(name, !mixed_vsync && level.vsync == value)) level.vsync = value, used = Column::VSync;
  }
  ImGui::TableNextColumn();
  if (check("##rescue", level.fall_rescue, mixed_rescue)) used = Column::FallRescue;
  return used;
}

void DrawLevels(config::Config& config) {
  ChooseDevice("##first", Say("Spieler 1", "Player 1"), config.first_device);
  ImGui::SameLine(0, ImGui::GetFontSize() * 2);
  ChooseDevice("##second", Say("Spieler 2", "Player 2"), config.second_device);
  ImGui::TextDisabled("%s", Say("Gilt in jedem Match ab dem nächsten Levelstart. Spieler 2 kann auch später mit F2 oder Start beitreten.",
                                "Applies to every match from the next level start. Player 2 can also join later with F2 or Start."));
  ImGui::Spacing();
  constexpr auto kTable = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp;
  if (!ImGui::BeginTable("levels", 4, kTable)) return;
  ImGui::TableSetupScrollFreeze(0, 2);
  ImGui::TableSetupColumn("Level", 0, 3);
  ImGui::TableSetupColumn(Say("Zwei Spieler", "Two players"), 0, 1.3f);
  ImGui::TableSetupColumn("VSync", 0, 2.7f);
  ImGui::TableSetupColumn(g_fall_rescue.c_str(), 0, 2);
  ImGui::TableHeadersRow();

  config::Level all = config.levels.begin()->second;
  const auto differs = [&](auto field) { return std::ranges::any_of(config.levels, [&](const auto& l) { return l.second.*field != all.*field; }); };
  const bool players = differs(&config::Level::two_players), vsync = differs(&config::Level::vsync), rescue = differs(&config::Level::fall_rescue);
  ImGui::PushID("all");
  ImGui::TableNextRow();
  ImGui::TableNextColumn();
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored({0.78f, 0.82f, 0.88f, 1}, "%s", Say("Alle Level", "All levels"));
  const Column used = LevelCells(all, players, vsync, rescue);
  for (auto& [area, level] : config.levels) {
    if (used == Column::Players) level.two_players = all.two_players;
    if (used == Column::VSync) level.vsync = all.vsync;
    if (used == Column::FallRescue) level.fall_rescue = all.fall_rescue;
  }
  ImGui::PopID();
  for (const auto& info : match::AllLevels()) {
    ImGui::PushID(info.area);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%.3s  %s", info.area, info.title);
    LevelCells(config.levels[info.area], false, false, false);
    ImGui::PopID();
  }
  ImGui::EndTable();
}

// `rules`: of our own rooms. In the room of somebody else theirs are shown instead.
void DrawRoom(match::Rules& own) {
  using match::Rules;
  const ranked::View view = ranked::GetView();
  const bool guest = view.in_room && !view.host && !view.ranked;
  Rules rules = guest ? view.rules : own;
  if (guest) ImGui::TextColored({0.78f, 0.82f, 0.88f, 1}, "%s", Say("Diese Regeln hat der Host festgelegt.", "These rules were set by the host."));
  else ImGui::TextDisabled("%s", Say("Gilt für Räume, die du öffnest, ab dem nächsten Match. Ranked spielt immer mit denselben Regeln.", "Applies to rooms you open, from the next match. Ranked always uses the same rules."));
  ImGui::Spacing();
  ImGui::BeginDisabled(guest);
  const float number_width = ImGui::GetFontSize() * 6;
  const auto number = [&](const char* id, int& value, int most) {
    ImGui::SetNextItemWidth(number_width);
    if (ImGui::InputInt(id, &value)) value = std::clamp(value, 1, most);
  };

  const bool points = rules.mode == Rules::Mode::Points;
  if (ImGui::RadioButton("Winner Only", !points) && points) rules.mode = Rules::Mode::WinnerOnly, rules.to_win = 3, rules.rounds = 0;
  ImGui::SameLine(ImGui::GetFontSize() * 9);
  ImGui::TextDisabled("%s", Say("Nur der Erste bekommt einen Punkt, wie in Ranked.", "Only the first one gets a point, as in Ranked."));
  if (ImGui::RadioButton("Points", points) && !points) rules.mode = Rules::Mode::Points, rules.to_win = 10, rules.rounds = 0;
  ImGui::SameLine(ImGui::GetFontSize() * 9);
  ImGui::TextDisabled("%s", Say("Ein Punkt für jeden, den du schlägst. Zu viert: 3, 2, 1, 0.", "One point for everybody you beat. With four players: 3, 2, 1, 0."));
  ImGui::Spacing();
  ImGui::AlignTextToFramePadding();
  if (rules.mode == Rules::Mode::WinnerOnly) {
    ImGui::TextUnformatted(Say("Siege zum Gewinnen", "Wins needed"));
    ImGui::SameLine();
    number("##wins", rules.to_win, match::kMostRounds);
  } else {
    if (ImGui::RadioButton(Say("Bis zu so vielen Punkten:", "First to this many points:"), rules.rounds == 0)) rules.rounds = 0;
    ImGui::SameLine();
    number("##points", rules.to_win, match::kMostPoints);
    ImGui::SameLine(0, ImGui::GetFontSize() * 2);
    if (ImGui::RadioButton(Say("Nach so vielen Runden:", "After this many rounds:"), rules.rounds != 0) && !rules.rounds) rules.rounds = 5;
    ImGui::SameLine();
    int rounds = rules.rounds ? rules.rounds : 5;
    const int before = rounds;
    number("##rounds", rounds, match::kMostRounds);
    if (rounds != before || rules.rounds) rules.rounds = rounds;
  }
  ImGui::Spacing();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(Say("Reihenfolge", "Order"));
  ImGui::SameLine();
  if (ImGui::RadioButton(Say("Zufällig", "Random"), !rules.in_order)) rules.in_order = false;
  ImGui::SameLine();
  if (ImGui::RadioButton(Say("Wie in der Liste", "As in the list"), rules.in_order)) rules.in_order = true;

  const auto all = match::DefaultPool();
  auto chosen = rules.levels.empty() ? all : rules.levels;
  const auto is_chosen = [&](const std::string& area) { return std::ranges::find(chosen, area) != chosen.end(); };
  ImGui::SameLine(0, ImGui::GetFontSize() * 2);
  ImGui::Text(Say("%d von %d Leveln", "%d of %d levels"), static_cast<int>(chosen.size()), static_cast<int>(all.size()));
  ImGui::SameLine();
  if (ImGui::Button(Say("Alle", "All"))) chosen = all;
  ImGui::Spacing();

  // In a fixed order the chosen ones come first, as they will be played.
  std::vector<std::string> rows = all;
  if (rules.in_order) {
    rows = chosen;
    for (const auto& area : all) if (!is_chosen(area)) rows.push_back(area);
  }
  auto changed = chosen;
  const auto swap = [&](std::size_t i, std::size_t with) { std::swap(changed[i], changed[with]); };
  constexpr auto kTable = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH;
  if (ImGui::BeginTable("maps", 3, kTable)) {
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 2);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch);
    for (std::size_t i = 0; i < rows.size(); ++i) {
      const std::string& area = rows[i];
      ImGui::PushID(area.c_str());
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      bool on = is_chosen(area);
      if (ImGui::Checkbox("##on", &on)) {
        if (on) changed.push_back(area);
        else if (chosen.size() > 1) std::erase(changed, area);  // one has to stay
      }
      ImGui::TableNextColumn();
      if (rules.in_order && i < chosen.size()) {
        ImGui::BeginDisabled(i == 0);
        if (ImGui::ArrowButton("##up", ImGuiDir_Up)) swap(i, i - 1);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(i + 1 == chosen.size());
        if (ImGui::ArrowButton("##down", ImGuiDir_Down)) swap(i, i + 1);
        ImGui::EndDisabled();
      }
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      const std::string place = rules.in_order && i < chosen.size() ? std::to_string(i + 1) + ".  " : "";
      const std::string text = place + area.substr(0, 3) + "  " + match::TitleOf(area);
      if (is_chosen(area)) ImGui::TextUnformatted(text.c_str());
      else ImGui::TextDisabled("%s", text.c_str());
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  ImGui::EndDisabled();
  if (guest) return;
  // Without an order of their own the levels stand as in the story. All of them: the empty list.
  if (!rules.in_order) {
    auto sorted = all;
    std::erase_if(sorted, [&](const std::string& area) { return std::ranges::find(changed, area) == changed.end(); });
    changed = std::move(sorted);
  }
  rules.levels = changed == all ? std::vector<std::string>{} : std::move(changed);
  own = match::Cleaned(std::move(rules));
}

// In the font of the game
void Heading(const char* text, float height, ImU32 color) {
  Canvas c;
  c.list = ImGui::GetWindowDrawList();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  c.Text(at.x / c.scale, at.y / c.scale, height, color, text);
  ImGui::Dummy({c.Width(text, height) * c.scale, height * 1.25f * c.scale});
}

void DrawSounds(config::Sounds& sounds) {
  Heading("Sounds", 30, kSilver);
  ImGui::TextDisabled("%s", Say("Nur die Töne der Mod. Bei 0 ist ein Ton aus.",
                                "Only the sounds of the mod. 0 turns one off."));
  const std::tuple<const char*, int*, std::optional<Cue>> rows[] = {
      {Say("Alle Sounds", "All sounds"), &sounds.all, std::nullopt},
      {Say("Gegner gefunden", "Opponent found"), &sounds.found, Cue::Found},
      {"Countdown", &sounds.tick, Cue::Tick},
      {Say("Start (LOS)", "Start (GO)"), &sounds.go, Cue::Go},
      {Say("Rundenende", "End of a round"), &sounds.round, Cue::RoundEnd},
      {Say("Matchende", "End of the match"), &sounds.match, Cue::MatchEnd},
  };
  if (!ImGui::BeginTable("sounds", 3, ImGuiTableFlags_BordersInnerH)) return;
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 11);
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 6);
  for (const auto& [name, value, cue] : rows) {
    ImGui::PushID(name);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    if (cue) ImGui::TextUnformatted(name);
    else ImGui::TextColored({0.78f, 0.82f, 0.88f, 1}, "%s", name);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderInt("##volume", value, 0, 100, *value ? "%d %%" : Say("aus", "off"), ImGuiSliderFlags_AlwaysClamp);
    ImGui::TableNextColumn();
    if (cue && ImGui::Button(Say("Anhören", "Listen"), {-1, 0})) Preview(*cue);
    ImGui::PopID();
  }
  ImGui::EndTable();
}

void DrawUpdate() {
  using update::State;
  Heading("Updates", 30, kSilver);
  const auto status = update::Now();
  ImGui::Text(Say("Diese Version: %s", "This version: %s"), POTCSR_VERSION);
  if (!status.error.empty()) ImGui::TextColored({1, 0.47f, 0.41f, 1}, "%s", status.error.c_str());
  switch (status.state) {
    case State::Off: ImGui::TextDisabled("%s", Say("In diesem Build aus.", "Off in this build.")); break;
    case State::Checking: ImGui::TextDisabled("%s", Say("Sieht nach ...", "Checking ...")); break;
    case State::Unknown: ImGui::TextDisabled("%s", Say("GitHub ist nicht erreichbar, beim nächsten Start sieht die Mod wieder nach.", "GitHub cannot be reached, the mod checks again at the next start.")); break;
    case State::Current: ImGui::TextUnformatted(Say("Du hast die neueste Version.", "You have the latest version.")); break;
    case State::Available:
      if (ImGui::Button((Say("Installieren: ", "Install: ") + status.version).c_str())) update::Download();
      ImGui::SameLine();
      if (ImGui::Button(Say("Im Browser ansehen", "See it in the browser"))) update::OpenWebsite();
      break;
    case State::Loading: ImGui::ProgressBar(static_cast<float>(status.percent) / 100); break;
    case State::Installed: ImGui::TextColored({0.47f, 0.9f, 0.47f, 1}, "%s", Say("Fertig. Die neue Version läuft nach einem Neustart des Spiels.", "Done. The new version runs after a restart of the game.")); break;
  }
}

// The colours of the menus of the game
class Style {
 public:
  Style() {
    const std::pair<ImGuiCol, ImU32> colors[] = {
        {ImGuiCol_WindowBg, IM_COL32(12, 16, 26, 245)},        {ImGuiCol_Border, IM_COL32(190, 200, 214, 200)},       {ImGuiCol_FrameBg, IM_COL32(58, 70, 94, 255)},  // empty boxes have to be seen
        {ImGuiCol_FrameBgHovered, IM_COL32(84, 102, 136, 255)}, {ImGuiCol_FrameBgActive, IM_COL32(84, 102, 136, 255)}, {ImGuiCol_CheckMark, kSilver},
        {ImGuiCol_SliderGrab, kSilver},                          {ImGuiCol_SliderGrabActive, kWhite},                   {ImGuiCol_Button, IM_COL32(40, 95, 150, 255)},
        {ImGuiCol_ButtonHovered, IM_COL32(60, 130, 195, 255)}, {ImGuiCol_ButtonActive, IM_COL32(70, 175, 235, 255)},  {ImGuiCol_Tab, IM_COL32(28, 46, 74, 255)},
        {ImGuiCol_TabHovered, IM_COL32(60, 130, 195, 255)},    {ImGuiCol_TabSelected, IM_COL32(40, 95, 150, 255)},    {ImGuiCol_TabSelectedOverline, kSilver},
        {ImGuiCol_TableHeaderBg, IM_COL32(28, 46, 74, 255)},   {ImGuiCol_TableRowBgAlt, IM_COL32(255, 255, 255, 10)}, {ImGuiCol_PlotHistogram, kSilver}};
    for (const auto& [what, color] : colors) ImGui::PushStyleColor(what, color);
    colors_ = static_cast<int>(std::size(colors));
    const float height = ImGui::GetIO().DisplaySize.y;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.0f, height / 540));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 5);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {height * 0.024f, height * 0.02f});
  }
  ~Style() {
    ImGui::PopStyleVar(5);
    ImGui::PopStyleColor(colors_);
  }

 private:
  int colors_ = 0;
};

}  // namespace

std::string RulesText(const match::Rules& rules) {
  std::string text = "Winner Only, ";
  if (rules.mode == match::Rules::Mode::WinnerOnly) text += rules.to_win == 1 ? Say("1 Sieg", "1 win") : std::to_string(rules.to_win) + Say(" Siege", " wins");
  else if (rules.rounds) text = "Points, " + std::to_string(rules.rounds) + (rules.rounds == 1 ? Say(" Runde", " round") : Say(" Runden", " rounds"));
  else text = std::string("Points, ") + Say("bis ", "first to ") + std::to_string(rules.to_win);
  if (!rules.levels.empty()) text += ", " + std::to_string(rules.levels.size()) + (rules.levels.size() == 1 ? Say(" Level", " level") : Say(" Level", " levels"));
  return text;
}

void OpenConfig(bool open, bool room) {
  if (open) g_fall_rescue = game::FallRescueName();
  g_show_room = open && room;
  g_open = open;
}

bool ConfigOpen() { return g_open; }

bool TickConfig(bool allowed) {
  static bool blocked = false, back_before = true;
  if (g_open && !allowed) g_open = false;
  const unsigned pad = game::PadButtons();
  const bool front = game::InFront();
  const auto down = [&](int key) { return front && (GetAsyncKeyState(key) & 0x8000) != 0; };
  const bool back = down(VK_ESCAPE) || (pad & XINPUT_GAMEPAD_B);
  if (g_open && back && !back_before) g_open = false;
  back_before = back || !g_open;  // the press that opened it does not count
  if (g_open) blocked = true;
  else if (!pad && !down(VK_ESCAPE) && !down(VK_RETURN) && !down(VK_LBUTTON)) blocked = false;  // the last press is not for the game
  // A click on another screen would leave the full screen. Windows forgets this after Alt-Tab, so again in every frame.
  static bool held = false;
  const auto picture = g_open ? Picture() : std::nullopt;
  if (picture) ClipCursor(&*picture);
  else if (held) ClipCursor(nullptr);
  held = picture.has_value();
  return blocked;
}

void DrawConfig() {
  auto& io = ImGui::GetIO();
  io.MouseDrawCursor = g_open;
  static bool was_open = false;
  static double opened = 0;
  if (was_open && !g_open) io.ClearInputKeys(), io.ClearInputMouse();
  if (!was_open && g_open) opened = game::Now();
  was_open = g_open;
  if (!was_open) return;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
  ReadInput();
  config::Config config = config::Current();
  if (config.levels.empty()) return;  // the game is still starting

  ImGui::PushFont(nullptr, std::max(14.0f, io.DisplaySize.y * 0.021f));
  ImGui::GetStyle().MouseCursorScale = std::max(1.0f, io.DisplaySize.y / 1080 * 1.4f);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, static_cast<float>(std::clamp((game::Now() - opened) / 0.15, 0.05, 1.0)));
  auto style = std::make_unique<Style>();
  const float width = std::min(io.DisplaySize.x * 0.94f, io.DisplaySize.y * 1.25f);
  ImGui::SetNextWindowSize({width, io.DisplaySize.y * 0.88f});
  ImGui::SetNextWindowPos({io.DisplaySize.x / 2, io.DisplaySize.y / 2}, 0, {0.5f, 0.5f});
  bool open = true;
  if (ImGui::Begin("PotcSR Config", &open, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
    const ImVec2 top = ImGui::GetCursorPos();
    const char* const close = Say("Schließen", "Close");
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - ImGui::CalcTextSize(close).x - 2 * ImGui::GetStyle().FramePadding.x);
    if (ImGui::Button(close)) open = false;
    ImGui::SetCursorPos(top);
    Heading("Config", 44, kSilver);
    if (ImGui::BeginTabBar("tabs")) {
      if (ImGui::BeginTabItem(Say("Level", "Levels"))) {
        DrawLevels(config);
        ImGui::EndTabItem();
      }
      const auto front = g_show_room.exchange(false) ? ImGuiTabItemFlags_SetSelected : 0;
      if (ImGui::BeginTabItem(Say("Freundesraum", "Friend room"), nullptr, front)) {
        DrawRoom(config.room);
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Settings")) {
        ImGui::Spacing();
        DrawSounds(config.sounds);
        ImGui::Dummy({0, ImGui::GetFontSize()});
        DrawUpdate();
        ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
    }
  }
  ImGui::End();
  style.reset();
  ImGui::PopStyleVar();
  ImGui::PopFont();
  config::Change(config);
  if (!open) g_open = false;
}

}  // namespace potcsr::ui
