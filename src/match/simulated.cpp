#include "match/simulated.h"

namespace potcsr::match {

SimulatedOpponent::SimulatedOpponent(Habits habits, std::uint32_t seed) : habits_(habits), random_(seed) {}

Time SimulatedOpponent::Between(Time low, Time high) { return std::uniform_int_distribution<Time>(low, high)(random_); }

void SimulatedOpponent::Update(Match& host, Time now) {
  const Time its_now = now + habits_.clock_offset;
  for (auto& message : host.TakeOutgoing()) {
    if (connected_) mail_.push_back({now + habits_.delay, false, std::move(message)});
  }
  while (!mail_.empty() && mail_.front().due <= now) {
    const Mail mail = std::move(mail_.front());
    mail_.pop_front();
    mail.to_host ? host.Receive(mail.message, now) : guest_.Receive(mail.message, its_now);
  }
  if (!connected_) return;
  guest_.Update(its_now);
  if (guest_.TakeLoad()) {
    loaded_at_ = its_now + Between(habits_.load_min, habits_.load_max);
    finish_after_ = Between(habits_.finish_min, habits_.finish_max);
  }
  if (guest_.phase() == Phase::Loading && its_now >= loaded_at_) guest_.Loaded(its_now);
  if (guest_.phase() == Phase::Racing && its_now >= guest_.start() + finish_after_) guest_.Finished(its_now, 0);
  for (auto& message : guest_.TakeOutgoing()) {
    message.peer = guest_.self();
    mail_.push_back({now + habits_.delay, true, std::move(message)});
  }
}

}  // namespace potcsr::match
