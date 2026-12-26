// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

namespace charadock {
// The SI12T already filters its electrode readings. Use only a short
// confirmation at rest, but retain the stronger speaker interruption guard.
struct HeadTouch {
  bool pressed = false;
  bool raw = false;
  uint32_t changedAt = 0;

  bool sample(uint32_t now, uint8_t strength, bool replying) {
    const bool interrupt = replying && !pressed;
    const bool down = strength >= (interrupt ? 2 : 1);
    if (down != raw) {
      raw = down;
      changedAt = now;
    }
    const uint32_t debounce = !down ? 35 : interrupt ? 600 : 12;
    return now - changedAt >= debounce ? down : pressed;
  }
};
} // namespace charadock
