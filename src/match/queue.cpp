#include "match/queue.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <tuple>
#include <utility>

namespace potcsr::match {

Queue::Step Queue::Next(Time now, std::uint64_t own, bool busy) {
  if (joining_ || busy) return {};
  if (const auto found = std::exchange(found_, std::nullopt)) {
    const QueueEntry* best = nullptr;
    const auto rank = [&](const QueueEntry& e) { return std::tuple(std::abs(e.rating - rating_), e.id); };
    std::map<std::uint64_t, Time> expected;
    for (const auto& e : *found) {
      if (own && e.id > own) {
        const auto before = expected_.find(e.id);
        const Time since = before == expected_.end() ? now : before->second;
        expected[e.id] = since;
        if (now - since < kYield) continue;
      }
      const auto avoided = avoid_.find(e.id);
      if (e.id == own || (avoided != avoid_.end() && now < avoided->second)) continue;
      if (!best || rank(e) < rank(*best)) best = &e;
    }
    expected_ = std::move(expected);
    if (best) {
      joining_ = best->id;
      open_ = false;
      return {Step::Kind::Join, *best};
    }
    if (!open_) {
      open_ = true;
      return {Step::Kind::Open};
    }
  }
  if (now < next_search_) return {};
  next_search_ = now + kSearchEvery;
  return {Step::Kind::Search};
}

void Queue::Failed(Time now) {
  avoid_[joining_] = now + kAvoid;
  joining_ = 0;
  found_.reset();
  next_search_ = now;
}

int NewRating(int own, int other, bool won) {
  const double expected = 1 / (1 + std::pow(10, (other - own) / 400.0));
  const int change = static_cast<int>(std::lround(32 * ((won ? 1 : 0) - expected)));
  return std::max(0, own + (won ? std::max(1, change) : std::min(-1, change)));
}

}  // namespace potcsr::match
