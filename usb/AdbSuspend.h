// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string_view>

namespace nabu {
// Match only the composite functions that init.nabu-ack73.rc actually binds.
// UDC state and sys.usb.state can stay "configured"/"adb" after the cable is
// removed, so require charger USB online as well.
inline bool needsAdbLock(bool online, std::string_view udc, std::string_view config,
                         std::string_view state) {
    return online && udc == "configured" && config == state &&
           (state == "adb" || state == "mtp,adb" || state == "ptp,adb");
}
}  // namespace nabu
