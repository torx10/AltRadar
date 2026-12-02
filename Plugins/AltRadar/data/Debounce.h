#pragma once

// Holds back a save until the edits stop: a slider dragged for a second is one write, not sixty.

#include <chrono>

namespace RadarData {

struct Debounce {
    using Clock = std::chrono::steady_clock;

    bool pending = false;
    Clock::time_point changedAt{};

    void Changed(Clock::time_point now) {
        pending = true;
        changedAt = now;
    }
    // True once nothing changed for `quiet` and no edit is in progress (a held slider, a field with focus).
    bool Due(Clock::time_point now, bool editing, Clock::duration quiet = std::chrono::seconds(1)) const {
        return pending && !editing && now - changedAt >= quiet;
    }
    void Done() { pending = false; }
};

} // namespace RadarData
