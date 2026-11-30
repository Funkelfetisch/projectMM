// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

/// How one boot moves the counts a crash loop and the switch-on gesture read, from how the previous boot ended.
///
/// A crash and a watchdog always fail a boot. A brownout under lit LEDs fails one at any age, from the draw on show when the chip sagged. Any other power loss, a power-on or a brownout whose draw was lost, fails one only under the lit LEDs of a young boot that outlasted a switch-on of the gesture: a supply that gave out.
///
/// Any other power loss is someone plugging the device in, or a USB PD supply renegotiating, so it starts the failed boots again from zero, and one replug ends a safe mode.

namespace mm::platform {

/// How the previous boot ended.
enum class BootEnd : uint8_t {
    Requested,   ///< a restart someone asked for, or an update
    PowerOn,     ///< the power went, by a switch or a supply that gave out
    Brownout,    ///< the supply sagged below what the chip runs on
    Abnormal,    ///< a panic or a watchdog
};

/// What the previous boot left behind.
struct PriorBoot {
    uint8_t powerOns = 0;    ///< switch-ons in a row, nonzero while the previous boot is inside the gesture window
    uint8_t restarts = 0;    ///< failed boots in a row before the previous boot ended
    bool young = false;      ///< the previous boot ended inside the window a supply gives out in
    uint16_t drawMa = 0;     ///< the LED draw the previous boot recorded, 0 when its LEDs stayed near dark
    uint16_t endDrawMa = 0;  ///< the LED draw on show when the previous boot ended, which survives a brownout; 0 when near dark or lost
};

/// The counts this boot starts with.
struct BootCount {
    uint8_t quickPowerOns = 0;      ///< switch-ons in a row, each within a few seconds of the last
    uint8_t abnormalRestarts = 0;   ///< failed boots in a row
    uint16_t failedDrawMa = 0;   ///< the LED draw a supply gave out at, 0 when the boot failed otherwise
    bool sagged = false;         ///< the previous boot browned out under the LEDs on show, which needs no second failure to limit them
};

/// Count this boot. A brownout between two switch-ons neither counts nor clears them, so a device that browns out still takes the gesture.
inline BootCount countBoot(BootEnd end, const PriorBoot& prior) {
    const auto bump = [](uint8_t n) { return static_cast<uint8_t>(n < 250 ? n + 1 : n); };
    BootCount count;
    if (end == BootEnd::Requested) return count;
    const bool gesture = end == BootEnd::PowerOn && prior.powerOns > 0;
    const bool powerLoss = end == BootEnd::PowerOn || end == BootEnd::Brownout;
    count.sagged = end == BootEnd::Brownout && prior.endDrawMa;
    const bool failed = end == BootEnd::Abnormal || count.sagged || (powerLoss && prior.young && prior.drawMa && !gesture);
    count.quickPowerOns = end == BootEnd::PowerOn ? bump(prior.powerOns) : prior.powerOns;
    count.abnormalRestarts = failed ? bump(prior.restarts) : 0;
    count.failedDrawMa = count.sagged ? prior.endDrawMa : failed && powerLoss ? prior.drawMa : 0;
    return count;
}

}  // namespace mm::platform
