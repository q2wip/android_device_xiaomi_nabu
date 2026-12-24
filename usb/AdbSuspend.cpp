// SPDX-License-Identifier: Apache-2.0
#define LOG_TAG "nabu-usb"

#include "AdbSuspend.h"

#include <aidl/android/system/suspend/ISystemSuspend.h>
#include <android-base/properties.h>
#include <android-base/unique_fd.h>
#include <android/binder_manager.h>
#include <fcntl.h>
#include <log/log.h>
#include <poll.h>
#include <unistd.h>
#include <thread>

namespace {
using aidl::android::system::suspend::ISystemSuspend;
using aidl::android::system::suspend::IWakeLock;
using aidl::android::system::suspend::WakeLockType;
using android::base::GetProperty;

constexpr char kState[] = "/sys/class/udc/a600000.usb/state";
constexpr char kChargerOnline[] = "/sys/class/power_supply/pm8150b-charger/online";

bool usbOnline() {
    android::base::unique_fd fd(open(kChargerOnline, O_RDONLY | O_CLOEXEC));
    char value = 0;
    return fd.get() >= 0 &&
           TEMP_FAILURE_RETRY(read(fd.get(), &value, 1)) == 1 && value == '1';
}

void monitorAdb() {
    // Separate from the HIDL callback worker. A slow or missing SystemSuspend
    // must not block role changes or USB port status notifications.
    std::shared_ptr<IWakeLock> lock;
    android::base::unique_fd fd;
    bool warned = false;
    while (true) {
        if (fd.get() < 0) fd.reset(open(kState, O_RDONLY | O_CLOEXEC));
        char buf[40];
        const ssize_t n = fd.get() < 0 ? -1 : TEMP_FAILURE_RETRY(pread(fd.get(), buf, sizeof(buf), 0));
        if (n <= 0) fd.reset();
        std::string_view udc(buf, n > 0 ? n : 0);
        if (!udc.empty() && udc.back() == '\n') udc.remove_suffix(1);

        // UDC state and sys.usb.* can stay configured/adb after unplugging.
        // The charger's USB online attribute follows VBUS presence on replug.
        const bool online = usbOnline();
        const bool wanted = nabu::needsAdbLock(online, udc,
                                              GetProperty("sys.usb.config", ""),
                                              GetProperty("sys.usb.state", ""));
        if (lock && (!wanted || !AIBinder_isAlive(lock->asBinder().get()))) {
            if (!lock->release().isOk()) ALOGW("ADB suspend token lost");
            lock.reset();
            ALOGI("Released nabu-usb-adb");
        }
        if (wanted && !lock) {
            const std::string name = std::string(ISystemSuspend::descriptor) + "/default";
            auto service = ISystemSuspend::fromBinder(
                    ndk::SpAIBinder(AServiceManager_checkService(name.c_str())));
            if (service && service->acquireWakeLock(WakeLockType::PARTIAL, "nabu-usb-adb",
                                                    &lock).isOk() && lock) {
                ALOGI("Acquired nabu-usb-adb");
                warned = false;
            } else {
                lock.reset();
                if (!warned) ALOGW("Cannot acquire USB partial wake lock, will retry");
                warned = true;
            }
        }

        // usb_gadget_set_state() notifies the UDC state attribute. Recheck
        // properties on timeout even if a configuration change was coalesced.
        if (fd.get() < 0) {
            sleep(2);
            continue;
        }
        pollfd pfd{fd.get(), POLLPRI, 0};
        const int timeout = lock ? 1000 : (udc == "configured" ? 1000 : 30000);
        int rc = TEMP_FAILURE_RETRY(poll(&pfd, 1, timeout));
        if (rc < 0 || (pfd.revents & (POLLHUP | POLLNVAL)) ||
            ((pfd.revents & POLLERR) && !(pfd.revents & POLLPRI))) {
            fd.reset();
            usleep(100000);
        }
    }
}
}  // namespace

void startNabuAdbMonitor() {
    std::thread(monitorAdb).detach();
}
