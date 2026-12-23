/*
 * AIDL Sensors HAL service entry point for nabu.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "NabuSensors"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include <string>

#include "Sensors.h"

int main(int /* argc */, char** argv) {
    ::android::base::InitLogging(argv);
    LOG(INFO) << "nabu Sensors HAL service starting";

    ABinderProcess_setThreadPoolMaxThreadCount(0);

    auto sensors = ndk::SharedRefBase::make<nabu::sensors::Sensors>();
    sensors->Initialize();

    const std::string instance =
            std::string(aidl::android::hardware::sensors::ISensors::descriptor) + "/default";
    binder_status_t status =
            AServiceManager_addService(sensors->asBinder().get(), instance.c_str());
    if (status != STATUS_OK) {
        LOG(FATAL) << "Failed to register " << instance << " status=" << status;
        return 1;
    }
    LOG(INFO) << "registered " << instance;

    ABinderProcess_joinThreadPool();
    return 0;
}
