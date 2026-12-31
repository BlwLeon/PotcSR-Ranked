#include "stats/history.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

#include "match/levels.h"
#include "match/queue.h"

namespace potcsr::stats {
namespace {

using json = nlohmann::json;

json Optional(const std::optional<Time>& time) { return time ? json(*time) : json(nullptr); }
std::optional<Time> ReadTime(const json& j, const char* name) {
  const auto found = j.find(name);
  return found != j.end() && found->is_number_integer() ? std::optional<Time>(found->get<Time>()) : std::nullopt;
}

std::string Line(const PlayedMatch& m) {
  json rounds = json::array();
  for (const auto& r : m.rounds) {
    rounds.push_back({{"area", r.area}, {"time", Optional(r.time)}, {"loading", Optional(r.loading)}, {"other_time", Optional(r.other_time)}, {"won", r.won}});
  }
  json line{{"when", m.when}, {"opponent", m.opponent}, {"opponent_id", m.opponent_id}, {"practice", m.practice}, {"finished", m.finished},
                  {"own", m.own_points}, {"other", m.other_points}, {"rounds", std::move(rounds)}, {"ranked", m.ranked}, {"won", m.won}, {"rating_before", m.rating_before},
                  {"rating", m.rating}, {"opponent_rating", m.opponent_rating}};
  if (!m.all_other_points.empty()) line["others"] = m.all_other_points;
  return line.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::optional<PlayedMatch> Parse(const std::string& line) {
  try {
    const json j = json::parse(line);
    PlayedMatch m{.when = j.at("when"), .opponent = j.value("opponent", ""), .opponent_id = j.value("opponent_id", std::uint64_t{0}),
                  .practice = j.value("practice", false), .finished = j.value("finished", true), .own_points = j.value("own", 0), .other_points = j.value("other", 0), .ranked = j.value("ranked", false),
                  .won = j.value("won", false), .rating_before = j.value("rating_before", 0), .rating = j.value("rating", 0), .opponent_rating = j.value("opponent_rating", 0)};
    if (j.contains("others")) m.all_other_points = j.at("others").get<std::vector<int>>();
    for (const auto& r : j.at("rounds")) {
      m.rounds.push_back({.area = r.at("area"), .time = ReadTime(r, "time"), .loading = ReadTime(r, "loading"), .other_time = ReadTime(r, "other_time"), .won = r.value("won", false)});
    }
    return m;
  } catch (const json::exception&) {
    return std::nullopt;
  }
}

void Lower(std::optional<Time>& best, Time time) { best = std::min(best.value_or(time), time); }

}  // namespace

History::History(std::filesystem::path file) : file_(std::move(file)) {
  std::ifstream in(file_, std::ios::binary);
  for (std::string line; std::getline(in, line);) {
    if (auto match = Parse(line)) matches_.push_back(std::move(*match));
  }
  in.close();
  std::string line;
  if (std::ifstream left(Running(), std::ios::binary); !std::getline(left, line)) return;
  if (const auto match = Parse(line)) Add(*match);
}

std::filesystem::path History::Running() const {
  auto running = file_;
  return running += ".running";
}

void History::Begin(const PlayedMatch& if_left) { std::ofstream(Running(), std::ios::binary | std::ios::trunc) << Line(if_left) << '\n'; }

int History::Rating() const {
  for (auto m = matches_.rbegin(); m != matches_.rend(); ++m) if (m->ranked) return m->rating;
  return match::kFirstRating;
}

bool History::Add(const PlayedMatch& match) {
  matches_.push_back(match);
  bool broken_end = false;  // the computer went off while a line was written
  if (std::ifstream in(file_, std::ios::binary | std::ios::ate); in && in.tellg() > 0) {
    in.seekg(-1, std::ios::end);
    broken_end = in.get() != '\n';
  }
  std::ofstream out(file_, std::ios::app | std::ios::binary);
  out << (broken_end ? "\n" : "") << Line(match) << '\n';
  out.flush();
  std::error_code ignored;
  std::filesystem::remove(Running(), ignored);
  return out.good();
}

std::optional<Time> History::Best(const std::string& area) const {
  std::optional<Time> best;
  for (const auto& m : matches_) {
    for (const auto& r : m.rounds) if (r.area == area && r.time) Lower(best, *r.time);
  }
  return best;
}

std::vector<LevelStats> History::Levels() const {
  std::vector<LevelStats> levels;
  for (const auto& info : match::AllLevels()) {
    LevelStats& level = levels.emplace_back(LevelStats{.area = info.area});
    Time sum = 0;
    for (const auto& m : matches_) {
      for (const auto& r : m.rounds) {
        if (r.area != level.area) continue;
        ++level.played;
        level.won += r.won;
        if (!r.time) continue;
        ++level.reached_end;
        sum += *r.time;
        Lower(level.best, *r.time);
        Lower(level.best_without_loading, *r.time - r.loading.value_or(0));
      }
    }
    if (level.reached_end) level.average = sum / level.reached_end;
  }
  return levels;
}

PlayedMatch FromMatch(const match::Match& match, std::int64_t when) {
  PlayedMatch played{.when = when, .finished = match.phase() == match::Phase::MatchResult, .own_points = match.own_points(), .other_points = match.other_points()};
  if (match.players().size() > 2) {
    for (const auto& p : match.players()) if (p.id != match.self()) played.all_other_points.push_back(p.points);
  }
  for (const auto& r : match.rounds()) {
    std::optional<Time> other;
    for (const auto& [player, time] : r.times) if (player != match.self()) Lower(other, time);
    played.rounds.push_back({.area = r.area, .time = r.TimeOf(match.self()), .loading = r.loading, .other_time = other, .won = r.winner == match.self()});
  }
  return played;
}

}  // namespace potcsr::stats
