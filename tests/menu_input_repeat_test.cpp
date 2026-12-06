#include "../src/input/menu_input_repeat.hpp"
#include <cassert>

int main() {
    using opennow::MenuInputRepeat;
    MenuInputRepeat repeat;
    constexpr unsigned up = PS5_PAD_BUTTON_UP;
    constexpr unsigned down = PS5_PAD_BUTTON_DOWN;
    constexpr unsigned left = PS5_PAD_BUTTON_LEFT;
    constexpr unsigned circle = PS5_PAD_BUTTON_CIRCLE;

    // The first physical press is immediate; holding does not repeat too soon.
    assert(repeat.update(up, up, 100000) == up);
    assert(repeat.update(0, up, 279999) == 0);
    assert(repeat.update(0, up, 280000) == up);
    assert(repeat.update(0, up, 334999) == 0);
    assert(repeat.update(0, up, 335000) == up);

    // Changing direction starts a fresh initial delay and preserves other edge presses.
    assert(repeat.update(down | circle, down, 340000) == (down | circle));
    assert(repeat.update(0, down, 519999) == 0);
    assert(repeat.update(0, down, 520000) == down);

    // Releasing clears the repeat state; the next tap is immediate again.
    assert(repeat.update(0, 0, 521000) == 0);
    assert(repeat.update(left, left, 522000) == left);
    repeat.reset();
    assert(repeat.update(0, left, 523000) == 0);
    assert(repeat.update(0, left, 702999) == 0);
    assert(repeat.update(0, left, 703000) == left);
}
