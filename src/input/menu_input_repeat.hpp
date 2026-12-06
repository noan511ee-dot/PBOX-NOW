#pragma once

#include <stddef.h>
extern "C" {
#include "../platform/ps5-pad.h"
}
#include <cstdint>

namespace opennow {

// Repeat only directional menu navigation. The original press remains edge-triggered;
// held directions repeat after a short delay and then at a steady cadence.
class MenuInputRepeat final {
public:
    static constexpr std::uint64_t initialDelayUs = 180000;
    static constexpr std::uint64_t intervalUs = 55000;

    unsigned update(unsigned pressed, unsigned held, std::uint64_t nowUs) noexcept {
        constexpr unsigned directions = PS5_PAD_BUTTON_UP | PS5_PAD_BUTTON_DOWN |
                                        PS5_PAD_BUTTON_LEFT | PS5_PAD_BUTTON_RIGHT;
        const unsigned current = held & directions;
        if (current != held_) {
            held_ = current;
            nextRepeatUs_ = current ? nowUs + initialDelayUs : 0;
            return pressed;
        }
        if (current && nextRepeatUs_ && nowUs >= nextRepeatUs_) {
            nextRepeatUs_ = nowUs + intervalUs;
            return pressed | current;
        }
        return pressed;
    }

    void reset() noexcept {
        held_ = 0;
        nextRepeatUs_ = 0;
    }

private:
    unsigned held_ = 0;
    std::uint64_t nextRepeatUs_ = 0;
};

} // namespace opennow
