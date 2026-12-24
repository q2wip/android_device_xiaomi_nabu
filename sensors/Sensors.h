/*
 * AIDL Sensors HAL for nabu backed by the Qualcomm Sensor Core (SSC).
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <aidl/android/hardware/sensors/BnSensors.h>

#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "EventDispatcher.h"
#include "SscClient.h"
#include "SscSensor.h"

namespace nabu::sensors {

class Sensors : public ::aidl::android::hardware::sensors::BnSensors {
  public:
    Sensors();
    ~Sensors() override;

    // Discovers SSC sensors before the service is registered with servicemanager.
    void Initialize();

    ::ndk::ScopedAStatus activate(int32_t in_sensorHandle, bool in_enabled) override;
    ::ndk::ScopedAStatus batch(int32_t in_sensorHandle, int64_t in_samplingPeriodNs,
                               int64_t in_maxReportLatencyNs) override;
    ::ndk::ScopedAStatus configDirectReport(
            int32_t in_sensorHandle, int32_t in_channelHandle,
            ::aidl::android::hardware::sensors::ISensors::RateLevel in_rate,
            int32_t* _aidl_return) override;
    ::ndk::ScopedAStatus flush(int32_t in_sensorHandle) override;
    ::ndk::ScopedAStatus getSensorsList(
            std::vector<::aidl::android::hardware::sensors::SensorInfo>* _aidl_return) override;
    ::ndk::ScopedAStatus initialize(
            const ::aidl::android::hardware::common::fmq::MQDescriptor<
                    ::aidl::android::hardware::sensors::Event,
                    ::aidl::android::hardware::common::fmq::SynchronizedReadWrite>&
                    in_eventQueueDescriptor,
            const ::aidl::android::hardware::common::fmq::MQDescriptor<
                    int32_t, ::aidl::android::hardware::common::fmq::SynchronizedReadWrite>&
                    in_wakeLockDescriptor,
            const std::shared_ptr<::aidl::android::hardware::sensors::ISensorsCallback>&
                    in_sensorsCallback) override;
    ::ndk::ScopedAStatus injectSensorData(
            const ::aidl::android::hardware::sensors::Event& in_event) override;
    ::ndk::ScopedAStatus registerDirectChannel(
            const ::aidl::android::hardware::sensors::ISensors::SharedMemInfo& in_mem,
            int32_t* _aidl_return) override;
    ::ndk::ScopedAStatus setOperationMode(
            ::aidl::android::hardware::sensors::ISensors::OperationMode in_mode) override;
    ::ndk::ScopedAStatus unregisterDirectChannel(int32_t in_channelHandle) override;

  private:
    SscSensor* FindSensorByHandle(int32_t handle);
    void OnReport(const ssc::SscUid& uid, uint32_t msg_id, const uint8_t* payload, size_t len);
    void OnServiceEvent(ssc::SscClient::ServiceEvent event);
    void RecoveryLoop();
    bool RediscoverAndRestore();

    ssc::SscClient client_;
    EventDispatcher dispatcher_;
    std::vector<std::unique_ptr<SscSensor>> sensors_;
    std::map<int32_t, SscSensor*> by_handle_;
    std::map<ssc::SscUid, SscSensor*> by_uid_;
    std::mutex state_mutex_;
    std::mutex initialize_mutex_;
    std::mutex recovery_mutex_;
    std::condition_variable recovery_cv_;
    std::thread recovery_thread_;
    std::atomic<bool> stop_recovery_{false};
    bool recovery_pending_ = false;
    std::atomic<bool> ssc_available_{false};
    std::shared_ptr<::aidl::android::hardware::sensors::ISensorsCallback> callback_;
};

}  // namespace nabu::sensors
