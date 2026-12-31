#include "ranked/session.h"

#include <algorithm>
#include <ctime>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <random>

#include "config/config.h"
#include "core/language.h"
#include "core/log.h"
#include "core/options.h"
#include "game/display.h"
#include "game/extras.h"
#include "game/game.h"
#include "game/menus.h"
#include "game/pad.h"
#include "game/watch.h"
#include "match/levels.h"
#include "match/queue.h"
#include "net/steam.h"
#include "steam/steam.h"
#include "update/update.h"

namespace potcsr::ranked {
namespace {

using match::Phase;

stats::History& History() {
  static stats::History history(GetOptions().folder / "history.jsonl");
  return history;
}

struct Session {
  match::Match& match;  // of the room, or `solo`
  std::unique_ptr<match::Match> solo;
  std::unique_ptr<match::SimulatedOpponent> opponent;  // solo without one: practice
  std::string to_load;    // the game did not accept it yet
  std::string from;       // practice: room to begin in, empty: the start of the level
  std::string room;       // practice: where the player is
  bool arriving = false;  // on the way to the first section that can be played
  int quiet_frames = 0;
  int seeded_level = -1;  // section that has got its random numbers
  int place = 0;  // on the route of the level
  int lost_frames = 0;
  Time loading_since = 0, in_loading_screens = 0;
  bool saved = false;
  std::string hint;  // about the settings of this level
  std::vector<Person> people;  // names stay when somebody leaves
  Phase seen = Phase::Idle;  // by Tick. The room can end a match before that
  int seen_round = 0;
  std::size_t rounds_seen = 0;
  Time decided = 0;  // the last of them
  stats::History before = History();  // a level comes only once in a match, so these are the times to beat
};

struct Search {
  match::Queue queue;
  int port = 0;
  Time joining_since = 0;  // 0: not on the way to somebody
  Time found_since = 0;    // 0: nobody there yet
  Time elsewhere_since = 0;  // 0: the player is in the title menu, or practises
};

std::unique_ptr<match::Room> g_room;
std::optional<Search> g_search;
std::optional<int> g_new_rating;     // after the ranked match of this room
std::unique_ptr<Session> g_session;  // a match
int g_session_number = 0;            // which match of the room it plays
bool g_to_title = false;
std::map<std::string, Time> g_practice_best;
std::mutex g_mutex;
View g_view;

std::filesystem::path ConfigFile() { return GetOptions().folder / "config.json"; }

// Whoever has never opened the config plays as before: VSync as in the options of the game, fall rescue on.
void LoadConfig() {
  int rescue = 1;
  std::ifstream(GetOptions().folder / "fall-rescue.txt") >> rescue;
  config::Change(config::Load(ConfigFile(), config::Defaults({.vsync = game::GetVSync(), .fall_rescue = rescue != 0})));
  config::TakeChanged();
}

// Of the level that is played, or whether it is on in any level.
bool FallRescue() {
  const auto config = config::Current();
  if (g_session) return config.Of(g_session->match.area()).fall_rescue;
  return std::ranges::any_of(config.levels, [](const auto& level) { return level.second.fall_rescue; });
}

// The settings of a level, right before it is loaded.
std::optional<config::VSync> g_own_vsync;  // of the player, while a match has another one

void Prepare(Session& s, const std::string& area) {
  const auto config = config::Current();
  const auto level = config.Of(area);
  if (!g_own_vsync) g_own_vsync = game::GetVSync();
  game::SetVSync(level.vsync, false);
  unsigned pads = 0;
  for (int i = 0; i < config::kControllers; ++i) pads |= game::PadConnected(i) << i;
  const int first = game::SetFirstPlayer(config.first_device);
  const int second = level.two_players ? config::SecondDevice(config.second_device, first, pads) : -1;
  s.hint = level.two_players && second < 0 ? Say("Kein Gerät für Spieler 2 gefunden, siehe Config im Menü PotcSR Ranked", "No device for player 2, see Config in the PotcSR Ranked menu") : "";
  game::SetSecondPlayer(second);
}

bool Running() {
  if (!g_session) return false;
  const Phase phase = g_session->match.phase();
  return phase != Phase::Idle && phase != Phase::MatchResult && phase != Phase::Aborted;
}

// Practice, or a match against the simulated opponent. The search goes on meanwhile.
bool Alone() { return g_session && g_session->solo; }
bool Practising() { return Alone() && !g_session->opponent; }

struct PauseItem {
  game::PauseRow row;
  std::function<void()> run;
};
constexpr int kPauseRooms = -4, kPauseKick = -3, kPauseMain = -2, kPauseFilms = -1;  // or the levels of a film
int g_pause_page = kPauseMain;

// The host of a room for friends
bool CanKick() { return g_room && !Alone() && g_room->role() == match::Role::Host && g_room->rating() == 0 && g_room->others(); }

bool CanEndRound() {
  if (!g_session || Alone()) return false;
  const auto& m = g_session->match;
  return m.role() == match::Role::Host && m.by_points() && m.phase() == Phase::Racing && (m.own_time() || m.given_up());
}

// Finished, but the round goes on: the game stands still behind our picture.
bool WaitsForOthers() {
  return g_session && g_session->match.phase() == Phase::Racing && g_session->match.own_time() && g_session->match.by_points();
}

std::vector<PauseItem> PauseItems() {
  if (!Running()) return {};
  std::vector<PauseItem> items;
  if (g_pause_page == kPauseKick && CanKick()) {
    for (const auto& m : g_room->members()) {
      if (m.id != g_room->self()) items.push_back({{.text = m.name, .confirm = Say("", "Kick ") + m.name + Say(" kicken?", "?")}, [id = m.id] { Kick(id); }});
    }
    return items;
  }
  if (g_pause_page == kPauseFilms) {
    for (int film = 0; film < match::kFilms; ++film) items.push_back({{.text = match::FilmTitle(film), .closes = false}, [film] { g_pause_page = film; }});
    return items;
  }
  if (g_pause_page == kPauseRooms && Practising()) {
    const std::string area = g_session->match.area();
    items.push_back({{.text = Say("Von Anfang an", "From the start")}, [area] { StartPractice(area); }});
    for (const char room : std::string(match::RoomsOf(area))) items.push_back({{.text = Say("Raum ", "Room ") + std::string(1, room)}, [area, room] { StartPractice(area, std::string(1, room)); }});
    return items;
  }
  if (g_pause_page >= 0) {
    for (int i = 0; i < match::kLevelsPerFilm; ++i) {
      const auto& level = match::AllLevels()[static_cast<std::size_t>(g_pause_page * match::kLevelsPerFilm + i)];
      items.push_back({{.text = level.title}, [area = level.area] { StartPractice(area); }});
    }
    return items;
  }
  items.push_back({{.text = game::FallRescueName() + (FallRescue() ? Say(": An", ": On") : Say(": Aus", ": Off")), .closes = false}, [] { SetFallRescue(!FallRescue()); }});
  items.push_back({{.text = Practising() && !g_session->from.empty() ? Say("Raum neu starten", "Restart room") : Say("Level neu starten", "Restart level")}, [] { RestartLevel(); }});
  if (Practising()) items.push_back({{.text = Say("Anderer Raum", "Another room"), .closes = false}, [] { g_pause_page = kPauseRooms; }});
  if (Practising()) items.push_back({{.text = Say("Anderes Level", "Another level"), .closes = false}, [] { g_pause_page = kPauseFilms; }});
  else if (CanEndRound()) items.push_back({{.text = Say("Runde beenden", "End round"), .confirm = Say("Für alle beenden?", "End it for everybody?")}, [] { EndRound(); }});
  else items.push_back({{.text = Say("Runde aufgeben", "Give up round"), .confirm = Say("Wirklich aufgeben?", "Really give up?")}, [] { GiveUpRound(); }});
  if (g_search) items.push_back({{.text = Say("Suche abbrechen", "Stop searching"), .closes = false}, [] { StopQueue(); }});
  else if (Practising()) items.push_back({{.text = Say("Ranked Match suchen", "Find ranked match"), .closes = false}, [] { StartQueue(); }});
  if (CanKick()) items.push_back({{.text = Say("Spieler kicken", "Kick a player"), .closes = false}, [] { g_pause_page = kPauseKick; }});
  if (Practising()) items.push_back({{.text = Say("Üben beenden", "Stop practicing")}, [] { Leave(); }});
  else items.push_back({{.text = Say("Match verlassen", "Leave match"),
                         .confirm = g_room && g_room->rating() > 0 && !Alone() ? Say("Sicher? Zählt als Niederlage", "Sure? Counts as a defeat") : Say("Wirklich verlassen?", "Really leave?")}, [] { Leave(); }});
  return items;
}

// The pause menu during a match has no way back to the port and no other extras.
void UpdatePauseMenu() {
  static std::vector<PauseItem> shown;  // what the player chose from
  if (const int choice = game::TakePauseChoice(); choice >= 0 && choice < static_cast<int>(shown.size()) && Running()) {
    log::Info("pause menu: row {}", choice);
    const auto run = shown[static_cast<std::size_t>(choice)].run;
    run();
  }
  if (!game::PauseRowsOpen()) g_pause_page = kPauseMain;
  auto items = PauseItems();
  if (!std::ranges::equal(items, shown, {}, &PauseItem::row, &PauseItem::row)) {
    std::vector<game::PauseRow> rows;
    for (const auto& item : items) rows.push_back(item.row);
    game::SetPauseRows("PotcSR Ranked", Say("Zurück", "Back"), std::move(rows));
  }
  shown = std::move(items);
}

// The game can drop a level that it had accepted, for example when the trailer starts.
constexpr int kLostFrames = 90;

// Some levels start their first film a few frames after the section.
constexpr int kQuietFrames = 5;

void Load(Session& s, const std::string& area) {
  s.to_load = area;
  s.arriving = true;
  s.place = 0;
  s.quiet_frames = 0;
  s.lost_frames = 0;
}

// Skips everything before the first playable section. True once the player could start.
bool Arrive(Session& s, const game::State& state) {
  if (!s.to_load.empty()) {
    game::SetPaused(false);
    if (state.next_level >= 0 || state.loading) return false;
    Prepare(s, s.to_load);
    if ((s.from.empty() ? game::LoadArea(s.to_load) : game::LoadFresh(s.to_load + "_" + s.from)).empty()) s.to_load.clear();  // else again in the next frame
    s.seeded_level = -1;
    return false;
  }
  if (state.next_level >= 0 || state.loading) return false;
  if (state.area != s.match.area()) {
    if (++s.lost_frames > kLostFrames) {
      log::Write("the game dropped the level, again");
      Load(s, s.match.area());
    }
    return false;
  }
  if (game::FilmRunning()) {
    s.quiet_frames = 0;
    game::SkipFilm();
    return false;
  }
  if (!game::IsPlayable(state) || ++s.quiet_frames < kQuietFrames) return false;
  return true;
}

void Play(Session& s, const game::State& state, Time now) {
  if (state.loading && !s.loading_since) s.loading_since = now;
  if (!state.loading && s.loading_since) {
    s.in_loading_screens += now - s.loading_since;
    s.loading_since = 0;
  }
  if (s.match.own_time()) return;
  if (s.arriving) {
    if (Arrive(s, state) && game::PlayersIn()) s.arriving = false;
    return;
  }
  if (s.match.given_up()) return;
  if (state.area == s.match.area()) {
    s.place = match::NextPlace(state.area, state.section, s.place);
    s.match.Reached(s.place);
    if (!state.status) return;
    s.match.Finished(now, s.in_loading_screens + (s.loading_since ? now - s.loading_since : 0));
    log::Info("own finish after {} us", *s.match.own_time());
  } else if (!state.loading && state.next_level < 0) {
    log::Write("left the level, back to its start");  // "back to the port" in the pause menu
    Load(s, s.match.area());
  }
}

// `name`: of the other one, can be empty
std::string TextOf(match::Reason reason, std::string name) {
  using match::Reason;
  if (name.empty()) name = Say("Der Gegner", "The opponent");
  switch (reason) {
    case Reason::None: return "";
    case Reason::Left: return name + Say(" ist gegangen", " has left");
    case Reason::ConnectionLost: return Say("Verbindung zu ", "Connection lost: ") + name + Say(" verloren", "");
    case Reason::NoAnswer: return Say("Der Raum antwortet nicht", "The room is not responding");
    case Reason::OtherVersion: return Say("Der andere hat eine andere Version der Mod", "The other player has a different version of the mod");
    case Reason::OwnLevel: return Say("Dein Level wurde nicht geladen", "Your level did not load");
    case Reason::OtherLevel: return Say("Das Level des Gegners wurde nicht geladen", "The opponent's level did not load");
    case Reason::RoomFull: return Say("Der Raum ist voll", "The room is full");
    case Reason::Kicked: return g_room && g_room->role() == match::Role::Host ? name + Say(" wurde gekickt", " was kicked") : Say("Der Host hat dich gekickt", "The host kicked you");
    case Reason::RoomBusy: return Say("Dort läuft gerade ein Match", "A match is already running there");
  }
  return "";
}

// "Anna, Ben and Cem"
template <typename F>
std::string Names(const std::vector<Person>& people, F&& wanted) {
  std::vector<std::string> names;
  for (std::size_t i = 1; i < people.size(); ++i) if (wanted(people[i])) names.push_back(people[i].name);
  std::string all;
  for (std::size_t i = 0; i < names.size(); ++i) all += (i == 0 ? "" : i + 1 == names.size() ? Say(" und ", " and ") : ", ") + names[i];
  return all;
}

const std::string& OwnName() {
  static std::string name;
  return name = steam::OwnName();
}

// Everybody in the room, we are the first one.
std::vector<Person> PeopleInRoom() {
  std::vector<Person> people;
  for (const auto& m : g_room->members()) {
    Person person{.id = m.id, .name = m.name, .steam = m.user, .rating = m.rating};
    people.insert(m.id == g_room->self() ? people.begin() : people.end(), std::move(person));
  }
  return people;
}

std::uint64_t RandomSeed() {
  std::random_device random;
  return (std::uint64_t{random()} << 32) | random();
}

void BeginRanked();
void SaveMatch(Session& s);

// The room begins its matches by itself when the message comes.
void FollowRoom() {
  if (!g_room || g_room->match_number() == g_session_number) return;
  g_session_number = g_room->match_number();
  if (Alone()) SaveMatch(*g_session);
  g_session.reset(new Session{.match = *g_room->match(), .people = PeopleInRoom()});
  g_to_title = false;
  log::Info("match {} in this room, as {}", g_session_number, g_room->role() == match::Role::Host ? "host" : "guest");
  if (g_room->rating() > 0) BeginRanked();
}

void RankedResult(stats::PlayedMatch& played, bool counts, bool won) {
  played.ranked = true;
  played.won = counts && won;
  played.rating_before = g_room->rating();
  played.opponent_rating = g_session->people.back().rating;
  played.rating = counts ? match::NewRating(played.rating_before, played.opponent_rating, won) : played.rating_before;
}

void BeginRanked() {
  g_search.reset();
  steam::CloseLobby();
  const Person& other = g_session->people.back();
  stats::PlayedMatch left{.when = std::time(nullptr), .opponent = other.name, .opponent_id = other.steam, .finished = false};
  RankedResult(left, true, false);
  History().Begin(left);
}

void SaveMatch(Session& s) {
  if (s.solo && !s.opponent) return;  // practice
  const bool ranked = !s.solo && g_room && g_room->rating() > 0;
  if (s.saved || (s.match.rounds().empty() && !ranked)) return;
  s.saved = true;
  auto played = stats::FromMatch(s.match, std::time(nullptr));
  played.practice = s.solo != nullptr;
  if (!s.solo) {
    played.opponent = Names(s.people, [](const Person&) { return true; });
    if (s.people.size() == 2) played.opponent_id = s.people.back().steam;
  }
  if (ranked) {
    // Whoever leaves has lost. If the line is cut or a level does not load, nobody can say whose fault it is.
    const bool over = s.match.phase() == Phase::MatchResult, other_left = s.match.reason() == match::Reason::Left;
    const bool counts = over || other_left || s.match.phase() != Phase::Aborted;
    RankedResult(played, counts, over ? played.own_points > played.other_points : other_left);
    if (counts) g_new_rating = played.rating;
    log::Info("ranked: {} -> {} against {}, {}", played.rating_before, played.rating, played.opponent_rating, !counts ? "does not count" : played.won ? "won" : "lost");
  }
  if (!History().Add(played)) log::Write("the match could not be saved");
}

constexpr Time kNotice = 5 * match::kSecond;  // from an opponent to the start: somebody may be practising

void Publish() {
  View view;
  if (g_session) {
    const auto& m = g_session->match;
    view = {.phase = m.phase(), .round = m.round(), .title = match::TitleOf(m.area()), .start = m.start(), .own_time = m.own_time(),
            .restarting = m.phase() == Phase::Racing && g_session->arriving, .own_points = m.own_points(), .other_points = m.other_points(),
            .host = m.role() == match::Role::Host, .rounds = m.rounds(), .best = g_session->before.Best(m.area()), .reason = TextOf(m.reason(), g_room ? g_room->problem_name() : "")};
    view.given_up = m.given_up();
    view.hint = g_session->hint;
    view.sections = static_cast<int>(std::string_view(match::RouteOf(m.area())).size());
    view.by_points = m.by_points();
    view.decided = g_session->decided;
    view.last_round = m.LastRound() && !m.rounds().empty();
    view.won = m.phase() == Phase::MatchResult && m.leader() == m.self();
    view.can_end_round = CanEndRound();
    view.practice = Practising();
    view.practice_room = g_session->room;
    view.practice_from = g_session->from;
    if (const auto best = g_practice_best.find(m.area()); view.practice && best != g_practice_best.end()) view.practice_best = best->second;
    view.people = g_session->people;
    for (const auto& p : m.players()) {
      const auto person = std::ranges::find(view.people, p.id, &Person::id);
      if (person != view.people.end()) person->points = p.points, person->out = p.out, person->gone = p.gone, person->place = p.place, person->time = p.time;
    }
    const auto ahead = m.MatchPoint();
    for (const auto& person : view.people) {
      if (std::ranges::find(ahead, person.id) != ahead.end()) view.match_point += (view.match_point.empty() ? "" : ", ") + (person.id == m.self() ? Say("Du", "You") : person.name);
    }
    for (const auto& r : m.rounds()) {
      const auto time = r.TimeOf(m.self());
      view.new_best.push_back(time && *time < g_session->before.Best(r.area).value_or(*time + 1));
    }
  }
  if (g_room && !Alone()) {
    view.host = g_room->role() == match::Role::Host;
    view.in_room = true;
    view.room = g_room->state();
    const auto in_room = PeopleInRoom();
    if (!g_session) view.people = in_room;
    const auto ready = [](const Person& p) { return std::ranges::find(g_room->members(), p.id, &match::Member::id)->ready; };
    view.in_room_with = std::max(0, static_cast<int>(in_room.size()) - 1);
    view.own_rematch = g_session && !in_room.empty() && ready(in_room.front());
    view.ready = Names(in_room, ready);
    view.not_ready = Names(in_room, [&](const Person& p) { return !ready(p); });
    view.can_invite = g_room->open();
    view.can_kick = CanKick();
    view.rules = g_room->rules();
    view.match_number = g_room->match_number();
    view.note = TextOf(g_room->problem(), g_room->problem_name());
    view.ranked = g_room->rating() > 0;
    view.own_rating = g_room->rating();
    view.new_rating = g_new_rating;
  }
  view.opponent = Names(view.people, [](const Person&) { return true; });
  if (g_search) {
    view.searching_since = g_search->queue.since();
    if (const auto people = g_room && g_search->found_since ? PeopleInRoom() : std::vector<Person>{}; people.size() > 1) {
      view.found_name = people.back().name.empty() ? "?" : people.back().name;
      view.found_rating = people.back().rating;
      view.found_since = g_search->found_since;
      view.found_start = g_search->found_since + kNotice;
    }
  }
  view.fall_rescue = FallRescue();
  view.to_title = g_to_title;
  const std::lock_guard lock(g_mutex);
  g_view = std::move(view);
}

}  // namespace

Time Now() { return static_cast<Time>(game::Now() * 1e6); }

const stats::History& GetHistory() { return History(); }

View GetView() {
  const std::lock_guard lock(g_mutex);
  return g_view;
}

std::string StartSolo(match::SimulatedOpponent::Habits habits, std::vector<std::string> pool, std::optional<std::uint64_t> seed) {
  if (g_room && !g_search) return "there is a room";
  if (Running()) return "a match is running";
  if (game::ReadState().level < 0) return Say("Das Spiel startet noch", "The game is still starting");
  const std::uint64_t number = seed.value_or(RandomSeed());
  auto solo = std::make_unique<match::Match>(match::Role::Host, match::Settings{.rules = {.levels = std::move(pool)}, .seed = number});
  match::Match& match = *solo;
  g_session.reset(new Session{.match = match, .solo = std::move(solo)});
  g_session->people = {{.id = 0, .name = OwnName(), .steam = steam::OwnId()}, {.id = 1, .name = Say("Übungsgegner", "Practice opponent")}};
  g_session->opponent = std::make_unique<match::SimulatedOpponent>(habits, static_cast<std::uint32_t>(number));
  g_to_title = false;
  log::Info("solo match, seed {}", number);
  g_session->match.Begin(Now());
  Publish();
  return {};
}

std::string StartPractice(const std::string& area, const std::string& room) {
  if (g_room && !g_search) return "there is a room";
  if (Running() && !Practising()) return "a match is running";
  if (game::ReadState().level < 0) return Say("Das Spiel startet noch", "The game is still starting");
  if (std::ranges::none_of(match::AllLevels(), [&](const auto& level) { return level.area == area; })) return "no such level";
  if (!room.empty() && (room.size() != 1 || std::string(match::RoomsOf(area)).find(room) == std::string::npos)) return "no such room";
  auto solo = std::make_unique<match::Match>(match::Role::Host, match::Settings{.rules = {.to_win = 1, .levels = {area}}, .seed = RandomSeed(), .players = {match::kHostPlayer}, .countdown = match::kSecond});
  match::Match& match = *solo;
  g_session.reset(new Session{.match = match, .solo = std::move(solo)});
  g_session->people = {{.id = 0, .name = OwnName(), .steam = steam::OwnId()}};
  g_session->from = room;
  g_session->room = room.empty() ? std::string(match::RoomsOf(area)).substr(0, 1) : room;
  g_to_title = false;
  log::Info("practice: {} {}", area, room);
  match.Begin(Now());
  Publish();
  return {};
}

std::string SwitchRoom(bool back) {
  if (!Practising() || !Running()) return "no practice";
  const std::string area = g_session->match.area(), rooms = match::RoomsOf(area);
  const auto now = rooms.find(g_session->room);
  return StartPractice(area, std::string(1, rooms[(now + (back ? rooms.size() - 1 : 1)) % rooms.size()]));
}

namespace {
std::string Enter(match::Role role, std::unique_ptr<net::Transport> transport, const std::string& own_name, int rating) {
  if (g_room) return "there is a room";
  if (Running() && !Alone()) return "a match is running";
  if (!Alone()) g_session.reset();
  g_session_number = 0;
  g_new_rating.reset();
  g_room = std::make_unique<match::Room>(role, std::move(transport), own_name, steam::OwnId(), rating, rating > 0 ? 2 : match::kMaxPlayers);
  log::Info("room: {}", role == match::Role::Host ? "opened" : "joining");
  Publish();
  return {};
}

const std::string& QueueVersion() {
  static const std::string version = std::to_string(match::kProtocol);
  return version;
}

std::unique_ptr<net::Transport> ConnectStranger(const match::QueueEntry* to, int port, std::string& error) {
  static_cast<void>(port);
  return to ? net::JoinSteam(steam::Sockets(), to->host, true, error) : net::HostSteam(steam::Sockets(), [](std::uint64_t) { return true; }, 1, true, error);
}

void DropRoom() {
  g_room.reset();
  steam::CloseLobby();
}

// Until the match begins, see BeginRanked.
void SearchOn(const game::State& state, Time now) {
  if (!g_search) return;
  const bool elsewhere = !Alone() && !state.title && !g_to_title && !state.loading && state.next_level < 0 && state.section != "1-MainIntro";
  if (!elsewhere) g_search->elsewhere_since = 0;
  else if (!g_search->elsewhere_since) g_search->elsewhere_since = now;
  // Between the end of practice and the title menu there is a moment that looks like it.
  if ((g_session && !Alone()) || (elsewhere && now - g_search->elsewhere_since > match::kSecond)) {
    log::Write("queue: stopped, the player does something else");
    return StopQueue();
  }
  Search& search = *g_search;
  using State = match::Room::State;
  const bool together = g_room && g_room->state() == State::Lobby;
  if (!together) search.found_since = 0;
  else if (!search.found_since) {
    search.found_since = now;
    log::Write("queue: found somebody");
  }
  if (together && g_room->role() == match::Role::Host) {
    if (now - search.found_since >= kNotice) StartMatch({}, std::nullopt);  // again in the next frame if the game is not ready
    return;
  }
  if (search.joining_since) {
    constexpr Time kPatience = 25 * match::kSecond;
    if (g_room && g_room->state() != State::Closed && now - std::max(search.joining_since, search.found_since) < kPatience) return;
    log::Info("queue: no match with this one, {}", g_room ? NameOf(g_room->problem()) : "no connection");
    search.joining_since = 0;
    DropRoom();
    search.queue.Failed(now);
  }
  if (const auto found = steam::TakeLobbies()) {
    std::vector<match::QueueEntry> entries;
    for (const auto& l : *found) entries.push_back({l.id, l.host, l.rating, l.port});
    if (!entries.empty()) log::Info("queue: {} waiting", entries.size());
    search.queue.Found(std::move(entries));
  }
  using Kind = match::Queue::Step::Kind;
  const auto step = search.queue.Next(now, steam::OwnLobby(), g_room && g_room->transport().Connected());
  const int rating = History().Rating();
  std::string error;
  if (step.kind == Kind::Search) {
    steam::SearchLobbies(QueueVersion());
    if (g_room) steam::OpenLobby(QueueVersion(), rating, search.port);  // again if Steam has refused it, otherwise nothing happens
  }
  if (step.kind == Kind::Open) {
    if (!g_room) {
      auto transport = ConnectStranger(nullptr, search.port, error);
      if (transport) error = Enter(match::Role::Host, std::move(transport), OwnName(), rating);
    }
    if (g_room) steam::OpenLobby(QueueVersion(), rating, search.port);
  }
  if (step.kind == Kind::Join) {
    DropRoom();
    search.joining_since = now;
    if (auto transport = ConnectStranger(&step.entry, search.port, error)) error = Enter(match::Role::Guest, std::move(transport), OwnName(), rating);
  }
  if (!error.empty()) log::Info("queue: {}", error);
}
}  // namespace

std::string StartQueue(int port) {
  if (!steam::Available()) return Say("Steam ist nicht erreichbar", "Steam cannot be reached");
  if (Running() && !Alone()) return "a match is running";
  if (update::Blocks()) return Say("Erst das Update installieren", "Install the update first");
  if (g_search) return {};
  if (g_room || (g_session && !Alone())) Leave();
  steam::TakeLobbies();  // an old answer
  g_search.emplace(Search{.queue = match::Queue(History().Rating(), Now()), .port = port});
  log::Info("queue: searching, rating {}", History().Rating());
  Publish();
  return {};
}

void StopQueue() {
  if (!g_search) return;
  g_search.reset();
  if (!g_session || Alone()) DropRoom();
  steam::CloseLobby();
  log::Write("queue: left");
  Publish();
}

std::string EnterRoom(match::Role role, std::unique_ptr<net::Transport> transport, const std::string& own_name) {
  if (g_search) return "still searching";
  return Enter(role, std::move(transport), own_name, 0);
}

namespace {
constexpr int kKnocking = 8;  // more than there are places, so that the others hear why they cannot come in
std::string Refused(const std::string& error) { return Say("Steam lehnt ab: ", "Steam refuses: ") + error; }
}  // namespace

std::string HostSteamRoom() {
  if (update::Blocks()) return Say("Erst das Update installieren", "Install the update first");
  std::string error;
  auto transport = net::HostSteam(steam::Sockets(), steam::IsFriend, kKnocking, false, error);
  return transport ? EnterRoom(match::Role::Host, std::move(transport), OwnName()) : Refused(error);
}

std::string JoinSteamRoom(std::uint64_t host) {
  if (update::Blocks()) return Say("Erst das Update installieren", "Install the update first");
  std::string error;
  auto transport = net::JoinSteam(steam::Sockets(), host, false, error);
  return transport ? EnterRoom(match::Role::Guest, std::move(transport), OwnName()) : Refused(error);
}

bool RoomOpen() { return g_room && !g_search && g_room->rating() == 0 && g_room->open(); }

std::string StartMatch(std::vector<std::string> pool, std::optional<std::uint64_t> seed) {
  if (!g_room) return "no room";
  if (game::ReadState().level < 0) return Say("Das Spiel startet noch", "The game is still starting");
  const std::uint64_t number = seed.value_or(RandomSeed());
  if (!pool.empty()) {
    auto rules = g_room->rules();
    rules.levels = std::move(pool);
    g_room->SetRules(std::move(rules));
  }
  if (!g_room->Start(Now(), number)) return "the other player is missing, or this is not the host";
  log::Info("match, seed {}", number);
  FollowRoom();
  Publish();
  return {};
}

std::string Rematch() {
  if (g_room && g_room->rating() > 0) return "not in ranked matches";
  if (!g_room || !g_room->others() || Running()) return "nobody to play against";
  g_room->WantRematch(Now(), RandomSeed());
  FollowRoom();
  Publish();
  return {};
}

net::Transport* Connection() { return g_room ? &g_room->transport() : nullptr; }

std::string RestartLevel() {
  if (Practising()) return StartPractice(std::string(g_session->match.area()), std::string(g_session->from));  // the clock begins again, also after the finish
  if (!g_session || g_session->match.phase() != Phase::Racing || g_session->match.own_time() || g_session->match.given_up()) return "no round is running";
  Load(*g_session, g_session->match.area());
  return {};
}

std::string GiveUpRound() {
  if (Practising()) return "this is practice";
  if (!g_session || g_session->match.phase() != Phase::Racing || g_session->match.own_time() || g_session->match.given_up()) return "no round is running";
  g_session->match.GiveUp(Now());
  return {};
}

std::string EndRound() {
  if (!CanEndRound()) return "nothing to end";
  log::Write("the host ends the round");
  g_session->match.EndRound(Now());
  return {};
}

std::string Kick(match::PlayerId player) {
  if (!CanKick() || !g_room->Kick(player, Now())) return "nobody to kick";
  log::Info("room: player {} kicked", player);
  Publish();
  return {};
}

std::string Leave() {
  const bool alone = Alone();
  if (g_search && !alone) return StopQueue(), std::string{};
  if (!g_session && !g_room) return "no match is running";
  if (g_room && !alone) log::Write("room: left");
  const bool played = g_session != nullptr;
  if (played) SaveMatch(*g_session);
  g_session.reset();
  if (!alone) g_room.reset();  // tells the other one
  if (played) {
    game::SetPaused(false);
    const game::State now = game::ReadState();
    g_to_title = !now.title || now.loading || now.next_level >= 0;  // a level that is still to come does not stop any more
  }
  Publish();
  return {};
}

void SetFallRescue(bool on) {
  auto config = config::Current();
  for (auto& [area, level] : config.levels) if (!g_session || area == g_session->match.area()) level.fall_rescue = on;
  config::Change(config);
  Publish();
}

bool BlocksInput() {
  if (!g_session) return false;
  const Phase phase = g_session->match.phase();
  return phase == Phase::Loading || phase == Phase::Ready || phase == Phase::Countdown || WaitsForOthers();
}

// Also between the matches
void WatchRoom() {
  if (!g_room) return;
  using State = match::Room::State;
  static State before = State::Closed;
  if (g_room->role() == match::Role::Host) g_room->SetRules(config::Current().room);  // ranked keeps its own
  g_room->Update(Now());
  FollowRoom();
  if (g_room->state() != before) {
    before = g_room->state();
    constexpr const char* kNames[] = {"waiting", "lobby", "playing", "closed"};
    log::Info("room: {} {} {}", kNames[static_cast<int>(before)], g_room->others() ? std::to_string(g_room->members().size()) + " players" : "", NameOf(g_room->problem()));
  }
}

void Tick() {
  History();  // reads the file at the start: a ranked match that the last run did not finish is lost
  const game::State state = game::ReadState();
  static bool config_loaded = false;
  if (!config_loaded && state.level >= 0) config_loaded = true, LoadConfig();
  if (config::TakeChanged() && !config::Save(ConfigFile(), config::Current())) log::Write("the config could not be saved");
  if (g_own_vsync && !Running() && !state.loading && state.next_level < 0) game::SetVSync(*std::exchange(g_own_vsync, std::nullopt), true);
  if (g_to_title) {
    if (state.title) g_to_title = state.loading || state.next_level >= 0;
    else if (game::GoToTitle().empty()) g_to_title = false;
  }
  steam::Tick();
  if (const auto host = steam::TakeJoinRequest()) {
    if (Running() && !Alone()) {
      log::Write("no room is joined during a match");
    } else {
      StopQueue();
      if (g_room || g_session) Leave();
      if (const std::string error = JoinSteamRoom(*host); !error.empty()) log::Info("room: {}", error);
    }
  }
  WatchRoom();
  SearchOn(state, Now());
  steam::AnnounceRoom(RoomOpen());
  if (g_session) {
    Session& s = *g_session;
    const Time now = Now();
    const Phase before = s.seen;
    const int round_before = s.seen_round;
    // Both players get the same random numbers in every section. They stay the same as long as both games ask for as many.
    if (state.level != s.seeded_level && !state.area.empty()) {
      s.seeded_level = state.level;
      game::SeedRandom(s.match.seed() ^ static_cast<std::uint32_t>(state.level) * 0x9E3779B9u);
    }
    if (s.match.phase() == Phase::Racing && !s.arriving && state.area == s.match.area() && game::IsPlayable(state)) s.room = state.section.back();
    if (s.match.phase() == Phase::Racing) Play(s, state, now);
    if (s.solo) {
      s.match.Update(now);
      if (s.opponent) s.opponent->Update(s.match, now);
      else s.match.TakeOutgoing();  // nobody to tell
    } else {
      g_room->UpdateMatch(now);
    }
    if (const auto area = s.match.TakeLoad()) {
      Load(s, *area);
      s.loading_since = s.in_loading_screens = 0;
    }
    if (s.match.phase() == Phase::Loading && Arrive(s, state) && !game::FadingIn() && game::PlayersIn()) {  // the input is blocked until the start
      s.arriving = false;
      s.match.Loaded(now);
    }
    const Phase phase = s.seen = s.match.phase();
    s.seen_round = s.match.round();
    if (phase == Phase::Ready || phase == Phase::Countdown || (WaitsForOthers() && !state.loading && state.next_level < 0)) game::SetPaused(true);
    if (before == Phase::Countdown && phase == Phase::Racing) {
      game::SetPaused(false);
      game::SeedRandom(s.match.seed());
      // The counter is the same for all programs on this computer, so two logs can be compared.
      log::Info("go, {} us after the start time, {:.6f} on the clock of the computer", now - s.match.start(), game::ComputerClock());
    }
    if (s.match.rounds().size() != s.rounds_seen) {
      s.rounds_seen = s.match.rounds().size();
      s.decided = now;
    }
    if (phase != before || s.match.round() != round_before) {
      log::Info("match: {} round={} area={} {}:{} {}", NameOf(phase), s.match.round(), s.match.area(), s.match.own_points(),
                s.match.other_points(), NameOf(s.match.reason()));
      if (phase == Phase::MatchResult || phase == Phase::Aborted) {
        game::SetPaused(false);
        g_to_title = true;
        SaveMatch(s);
        if (Practising() && s.match.own_time() && s.from.empty()) {
          const auto [best, first] = g_practice_best.try_emplace(s.match.area(), *s.match.own_time());
          best->second = std::min(best->second, *s.match.own_time());
        }
      }
    }
  }
  UpdatePauseMenu();
  game::AllowSaving(!Running());
  game::AllowHints(!Running());
  if (Running()) game::DropWaitingPlayers();
  game::StartWithPlayers(Running() && g_session->arriving);
  game::KeepInputDevice(Running() && !state.area.empty() && !state.loading);
  static bool extras_ours = false;  // a match can also end between two ticks
  if (Running()) {
    game::HoldTrailer();
    if (!state.area.empty() && !state.loading) game::CloseTitlePages();
  }
  if (Running()) game::AllowOnlyFallRescue(FallRescue());
  else if (extras_ours) game::ExtrasOff();
  extras_ours = Running();
  Publish();
}

}  // namespace potcsr::ranked
