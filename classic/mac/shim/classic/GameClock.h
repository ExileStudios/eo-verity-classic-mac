#pragma once

#include <cstdint>
#include <optional>
#include <utility>

namespace classic {

// Mac seconds at launch plus elapsed host time. Replayed keyboard polls use the time each poll was due.
struct GameClock {
    std::uint32_t start_seconds = 0;
    std::optional<double> timer_ms;

    struct Reading {
        std::uint32_t seconds;
        int milliseconds;
    };

    template <class Host> Reading Read(Host& host) const
    {
        const auto elapsed_ms = timer_ms ? static_cast<std::uint64_t>(*timer_ms) : host.NowMs();
        return {start_seconds + static_cast<std::uint32_t>(elapsed_ms / 1000), static_cast<int>(elapsed_ms % 1000)};
    }
};

extern GameClock game_clock;

class TimerTime {
public:
    explicit TimerTime(double due_ms) : previous_(std::exchange(game_clock.timer_ms, due_ms)) {}
    ~TimerTime() { game_clock.timer_ms = previous_; }
    TimerTime(const TimerTime&) = delete;
    TimerTime& operator=(const TimerTime&) = delete;

private:
    std::optional<double> previous_;
};

} // namespace classic
