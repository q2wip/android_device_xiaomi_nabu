/*
 * Copyright (C) 2016-2021 The Android Open Source Project
 * Copyright (C) 2018-2024 The LineageOS Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include <assert.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/types.h>
#include <unistd.h>
#include <fstream>
#include <iostream>

#include <cutils/uevent.h>
#include <sys/epoll.h>
#include <utils/Errors.h>
#include <utils/StrongPointer.h>

#include "Usb.h"

namespace android {
namespace hardware {
namespace usb {
namespace V1_3 {
namespace implementation {

Return<bool> Usb::enableUsbDataSignal(bool enable) {
    bool result = true;
    ALOGI("Userspace turn %s USB data signaling", enable ? "on" : "off");
    if (enable) {
        if (!WriteStringToFile("1", mDevicePath + USB_DATA_PATH)) {
            ALOGE("Not able to turn on usb connection notification");
            result = false;
        }
        if (!WriteStringToFile(mGadgetName, PULLUP_PATH)) {
            ALOGW("Gadget cannot be pulled up");
        }
    } else {
        if (!WriteStringToFile("1", mDevicePath + ID_PATH)) {
            ALOGW("Not able to turn off host mode");
        }
        if (!WriteStringToFile("0", mDevicePath + VBUS_PATH)) {
            ALOGW("Not able to set Vbus state");
        }
        if (!WriteStringToFile("0", mDevicePath + USB_DATA_PATH)) {
            ALOGE("Not able to turn off usb connection notification");
            result = false;
        }
        if (!WriteStringToFile("none", PULLUP_PATH)) {
            ALOGW("Gadget cannot be pulled down");
        }
    }
    return result;
}

// Set by the signal handler to destroy the thread
volatile bool destroyThread;

// Only the external Type-C connector participates in Android port roles.
// TCPM owns role negotiation. Do not force a role on cable insertion.
static const char kPort[] = "/sys/class/typec/port0";

static std::string activeRole(const char* field) {
    std::string line;
    if (!android::base::ReadFileToString(std::string(kPort) + "/" + field, &line)) return {};
    auto left = line.find('[');
    if (left == std::string::npos) return {};
    auto right = line.find(']', left + 1);
    if (right == std::string::npos) return {};
    return line.substr(left + 1, right - left - 1);
}

Return<void> Usb::switchRole(const hidl_string& portName, const PortRole& role) {
    pthread_mutex_lock(&mLock);
    auto cb = mCallback_1_0;
    pthread_mutex_unlock(&mLock);
    if (cb && !cb->notifyRoleSwitchStatus(portName, role, Status::ERROR).isOk())
        ALOGW("Could not notify unsupported role change");
    return Void();
}

static Status getPortStatusHelper(hidl_vec<PortStatus>* ports, bool legacy) {
    ports->resize(1);
    auto& port = (*ports)[0];
    auto& v11 = port.status_1_1;
    auto& base = v11.status;
    base.portName = "port0";
    base.canChangeMode = base.canChangeDataRole = base.canChangePowerRole = false;
    base.supportedModes = legacy ? V1_0::PortMode::DRP : V1_0::PortMode::NONE;
    v11.supportedModes = PortMode_1_1::UFP | PortMode_1_1::DFP;
    base.currentMode = V1_0::PortMode::NONE;
    v11.currentMode = PortMode_1_1::NONE;
    base.currentPowerRole = PortPowerRole::NONE;
    base.currentDataRole = PortDataRole::NONE;
    port.contaminantProtectionStatus = ContaminantProtectionStatus::NONE;
    port.contaminantDetectionStatus = ContaminantDetectionStatus::NOT_SUPPORTED;

    if (access("/sys/class/typec/port0-partner", F_OK) != 0) return Status::SUCCESS;
    auto data = activeRole("data_role");
    auto power = activeRole("power_role");
    if ((data != "device" && data != "host") || (power != "sink" && power != "source"))
        return Status::ERROR;
    base.currentDataRole = data == "host" ? PortDataRole::HOST : PortDataRole::DEVICE;
    base.currentPowerRole = power == "source" ? PortPowerRole::SOURCE : PortPowerRole::SINK;
    v11.currentMode = data == "host" ? PortMode_1_1::DFP : PortMode_1_1::UFP;
    if (legacy)
        base.currentMode = data == "host" ? V1_0::PortMode::DFP : V1_0::PortMode::UFP;
    return Status::SUCCESS;
}

Return<void> Usb::queryPortStatus() {
    hidl_vec<PortStatus> currentPortStatus_1_2;
    hidl_vec<V1_1::PortStatus_1_1> currentPortStatus_1_1;
    hidl_vec<V1_0::PortStatus> currentPortStatus;
    Status status;
    pthread_mutex_lock(&mLock);
    auto cb = mCallback_1_0;
    pthread_mutex_unlock(&mLock);
    sp<IUsbCallback> callback_V1_2 = IUsbCallback::castFrom(cb);
    sp<V1_1::IUsbCallback> callback_V1_1 = V1_1::IUsbCallback::castFrom(cb);

    if (cb != NULL) {
        if (callback_V1_1 != NULL) {      // 1.1 or 1.2
            if (callback_V1_2 == NULL) {  // 1.1 only
                status = getPortStatusHelper(&currentPortStatus_1_2, false);
                currentPortStatus_1_1.resize(currentPortStatus_1_2.size());
                for (unsigned long i = 0; i < currentPortStatus_1_2.size(); i++)
                    currentPortStatus_1_1[i] = currentPortStatus_1_2[i].status_1_1;
            } else  // 1.2 only
                status = getPortStatusHelper(&currentPortStatus_1_2, false);
        } else {  // 1.0 only
            status = getPortStatusHelper(&currentPortStatus_1_2, true);
            currentPortStatus.resize(currentPortStatus_1_2.size());
            for (unsigned long i = 0; i < currentPortStatus_1_2.size(); i++)
                currentPortStatus[i] = currentPortStatus_1_2[i].status_1_1.status;
        }

        Return<void> ret;

        if (callback_V1_2 != NULL)
            ret = callback_V1_2->notifyPortStatusChange_1_2(currentPortStatus_1_2, status);
        else if (callback_V1_1 != NULL)
            ret = callback_V1_1->notifyPortStatusChange_1_1(currentPortStatus_1_1, status);
        else
            ret = cb->notifyPortStatusChange(currentPortStatus, status);

        if (!ret.isOk()) ALOGE("queryPortStatus_1_1 error %s", ret.description().c_str());
    } else {
        ALOGI("Notifying userspace skipped. Callback is NULL");
    }
    return Void();
}

struct data {
    int uevent_fd;
    android::hardware::usb::V1_3::implementation::Usb* usb;
};

Return<void> Usb::enableContaminantPresenceDetection(const hidl_string& portName __unused,
                                                     bool enable __unused) {
    ALOGI("Contaminant Presence Detection is not supported");
    return Void();
}

Return<void> Usb::enableContaminantPresenceProtection(const hidl_string& portName __unused,
                                                      bool enable __unused) {
    ALOGI("Contaminant Presence Protection is not supported");
    return Void();
}

static void uevent_event(uint32_t /*epevents*/, struct data* payload) {
    char msg[UEVENT_MSG_LEN + 2];
    char* cp;
    int n;

    n = uevent_kernel_multicast_recv(payload->uevent_fd, msg, UEVENT_MSG_LEN);
    if (n <= 0) return;
    if (n >= UEVENT_MSG_LEN) /* overflow -- discard */
        return;

    msg[n] = '\0';
    msg[n + 1] = '\0';
    cp = msg;

    while (*cp) {
        if (!strcmp(cp, "SUBSYSTEM=typec") || !strcmp(cp, "SUBSYSTEM=usb_role") ||
            !strcmp(cp, "SUBSYSTEM=android_usb")) {
            // Partner removal and role changes can precede sysfs cleanup.
            usleep(100000);
            if (!payload->usb->queryPortStatus().isOk()) ALOGW("USB refresh failed");
            break;
        }
        cp += strlen(cp) + 1;
    }
}

void* work(void* param) {
    int epoll_fd, uevent_fd;
    struct epoll_event ev;
    int nevents = 0;
    struct data payload;

    ALOGE("creating thread");

    uevent_fd = uevent_open_socket(64 * 1024, true);

    if (uevent_fd < 0) {
        ALOGE("uevent_init: uevent_open_socket failed\n");
        return NULL;
    }

    payload.uevent_fd = uevent_fd;
    payload.usb = (android::hardware::usb::V1_3::implementation::Usb*)param;

    fcntl(uevent_fd, F_SETFL, O_NONBLOCK);

    ev.events = EPOLLIN;
    ev.data.ptr = (void*)uevent_event;

    epoll_fd = epoll_create(64);
    if (epoll_fd == -1) {
        ALOGE("epoll_create failed; errno=%d", errno);
        goto error;
    }

    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, uevent_fd, &ev) == -1) {
        ALOGE("epoll_ctl failed; errno=%d", errno);
        goto error;
    }

    while (!destroyThread) {
        struct epoll_event events[64];

        nevents = epoll_wait(epoll_fd, events, 64, -1);
        if (nevents == -1) {
            if (errno == EINTR) continue;
            ALOGE("usb epoll_wait failed; errno=%d", errno);
            break;
        }

        for (int n = 0; n < nevents; ++n) {
            if (events[n].data.ptr)
                (*(void (*)(int, struct data* payload))events[n].data.ptr)(events[n].events,
                                                                           &payload);
        }
    }

    ALOGI("exiting worker thread");
error:
    close(uevent_fd);

    if (epoll_fd >= 0) close(epoll_fd);

    return NULL;
}

void sighandler(int sig) {
    if (sig == SIGUSR1) {
        destroyThread = true;
        ALOGI("destroy set");
        return;
    }
    signal(SIGUSR1, sighandler);
}

Return<void> Usb::setCallback(const sp<V1_0::IUsbCallback>& callback) {
    sp<V1_1::IUsbCallback> callback_V1_1 = V1_1::IUsbCallback::castFrom(callback);
    sp<IUsbCallback> callback_V1_2 = IUsbCallback::castFrom(callback);

    if (callback != NULL)
        if (callback_V1_1 == NULL) ALOGI("Registering 1.0 callback");

    pthread_mutex_lock(&mLock);
    /*
     * When both the old callback and new callback values are NULL,
     * there is no need to spin off the worker thread.
     * When both the values are not NULL, we would already have a
     * worker thread running, so updating the callback object would
     * be suffice.
     */
    if ((mCallback_1_0 == NULL && callback == NULL) ||
        (mCallback_1_0 != NULL && callback != NULL)) {
        /*
         * Always store as V1_0 callback object. Type cast to V1_1
         * when the callback is actually invoked.
         */
        mCallback_1_0 = callback;
        pthread_mutex_unlock(&mLock);
        return Void();
    }

    mCallback_1_0 = callback;
    ALOGI("registering callback");

    // Kill the worker thread if the new callback is NULL.
    if (mCallback_1_0 == NULL) {
        pthread_mutex_unlock(&mLock);
        if (!pthread_kill(mPoll, SIGUSR1)) {
            pthread_join(mPoll, NULL);
            ALOGI("pthread destroyed");
        }
        return Void();
    }

    destroyThread = false;
    signal(SIGUSR1, sighandler);

    /*
     * Create a background thread if the old callback value is NULL
     * and being updated with a new value.
     */
    if (pthread_create(&mPoll, NULL, work, this)) {
        ALOGE("pthread creation failed %d", errno);
        mCallback_1_0 = NULL;
    }

    pthread_mutex_unlock(&mLock);
    return Void();
}

// Protects *usb assignment
pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
Usb* usb;

Usb::Usb(std::string deviceName, std::string gadgetName)
    : mGadgetName(gadgetName) {
    if (access(SOC_PLATFORM_PATH, F_OK) == 0) {
        mDevicePath = SOC_PLATFORM_PATH + deviceName + "/";
    } else if (access(SOC_PATH, F_OK) == 0) {
        mDevicePath = SOC_PATH + deviceName + "/";
    }

    pthread_mutex_lock(&lock);
    // Make this a singleton class
    assert(usb == NULL);
    usb = this;
    pthread_mutex_unlock(&lock);
}

}  // namespace implementation
}  // namespace V1_3
}  // namespace usb
}  // namespace hardware
}  // namespace android
