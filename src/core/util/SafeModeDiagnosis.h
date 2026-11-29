// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <cstring>

/// Why a device failed its boots, and the current limit that keeps its supply up.
///
/// A supply that gives out reads as a brownout, or as a power-on when it cuts the chip off entirely. Both count as power. The LED draw the failed boot reached, estimated as `maxCurrent` estimates it, places the limit below the point where the supply gave out.

namespace mm {

/// The cause of a safe mode.
struct SafeModeDiagnosis {
    bool power = false;    ///< the supply gave out, rather than the firmware crashing
    uint16_t drawMa = 0;   ///< the estimated LED draw the failed boot had reached, 0 when unknown
};

/// Below this draw the LEDs are not what overloads the supply, so a limit would not help.
constexpr uint16_t kSafeModeMinLimitMa = 200;

/// Diagnose from how the failed boot ended and the draw it had reached.
inline SafeModeDiagnosis diagnoseSafeMode(const char* resetReason, uint16_t failedDrawMa) {
    SafeModeDiagnosis d;
    d.power = resetReason && (std::strcmp(resetReason, "POWERON") == 0 || std::strcmp(resetReason, "BROWNOUT") == 0);
    d.drawMa = failedDrawMa;
    return d;
}

/// The `maxCurrent` that keeps a supply up which gave out at this draw: 80 % of it, in 50 mA steps, or 0 when no LED limit helps.
inline uint16_t supplyLimit(uint16_t failedDrawMa) {
    const uint32_t limit = uint32_t{failedDrawMa} * 8 / 10 / 50 * 50;
    return limit >= kSafeModeMinLimitMa ? static_cast<uint16_t>(limit) : 0;
}

}  // namespace mm
