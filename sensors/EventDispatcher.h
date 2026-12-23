/*
 * Event FMQ + wake lock dispatcher for the nabu sensors HAL.
 *
 * Adapted from the LineageOS mainline Sensors HAL (Apache-2.0).
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <aidl/android/hardware/common/fmq/MQDescriptor.h>
#include <aidl/android/hardware/common/fmq/SynchronizedReadWrite.h>
#include <aidl/android/hardware/sensors/Event.h>
#include <fmq/AidlMessageQueue.h>
#include <fmq/EventFlag.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace nabu::sensors {

class EventDispatcher {
  public:
    using Event = ::aidl::android::hardware::sensors::Event;
    using SynchronizedReadWrite = ::aidl::android::hardware::common::fmq::SynchronizedReadWrite;
    template <typename T>
    using MQDescriptor =
            ::aidl::android::hardware::common::fmq::MQDescriptor<T, SynchronizedReadWrite>;

    EventDispatcher() = default;
    ~EventDispatcher();

    EventDispatcher(const EventDispatcher&) = delete;
    EventDispatcher& operator=(const EventDispatcher&) = delete;

    bool Initialize(const MQDescriptor<Event>& event_queue_descriptor,
                    const MQDescriptor<int32_t>& wake_lock_descriptor);
    void Shutdown();
    void PostEvents(const std::vector<Event>& events, bool wakeup);

  private:
    void DeleteEventFlagLocked();
    void StopWakeLockThread();
    void WakeLockThread();
    void UpdateWakeLock(int32_t events_written, int32_t events_handled);

    std::mutex write_mutex_;
    std::unique_ptr<::android::AidlMessageQueue<Event, SynchronizedReadWrite>> event_queue_;
    std::unique_ptr<::android::AidlMessageQueue<int32_t, SynchronizedReadWrite>> wake_lock_queue_;
    ::android::hardware::EventFlag* event_queue_flag_ = nullptr;

    std::mutex wake_lock_mutex_;
    uint32_t outstanding_wake_up_events_ = 0;
    bool has_wake_lock_ = false;
    std::chrono::steady_clock::time_point auto_release_time_;
    std::thread wake_lock_thread_;
    std::atomic<bool> wake_lock_thread_run_{false};
    std::atomic<uint64_t> dropped_events_{0};
};

}  // namespace nabu::sensors
