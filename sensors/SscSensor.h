/*
 * One Qualcomm Sensor Core (SSC) sensor exposed through AIDL.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <aidl/android/hardware/sensors/Event.h>
#include <aidl/android/hardware/sensors/SensorInfo.h>
#include <aidl/android/hardware/sensors/SensorType.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "SscWire.h"

namespace nabu::sensors {

using ::aidl::android::hardware::sensors::Event;
using ::aidl::android::hardware::sensors::SensorInfo;
using ::aidl::android::hardware::sensors::SensorType;

enum class SscKind {
    kAccelerometer,
    kGyroscope,
    kMagnetometer,
    kLight,
    kProximity,
    kOrientation,
    kPickup,
};

struct SscKindSpec {
    SscKind kind;
    const char* data_type;
    const char* label;
    SensorType android_type;
    bool vec3;
    bool default_on_change;
    bool default_wake_up;
    float default_max_range;
    float default_resolution;
    float default_power;
    int32_t default_min_delay_us;
    int32_t default_max_delay_us;
};

const std::vector<SscKindSpec>& AllSscKinds();
const SscKindSpec& SpecFor(SscKind kind);

class SscSensor {
  public:
    using EmitCallback = std::function<void(const Event& event, bool wakeup)>;

    SscSensor(const SscKindSpec& spec, int32_t handle, const ssc::SscUid& uid,
              const ssc::SscAttrResponse& attrs);

    const SensorInfo& info() const { return info_; }
    const ssc::SscUid& uid() const { return uid_; }
    void SetUid(const ssc::SscUid& uid) { uid_ = uid; }
    bool continuous() const { return continuous_; }
    float sample_rate() const { return sample_rate_; }
    bool active() const { return active_.load(); }
    bool is_wake_up() const;

    void SetCallback(EmitCallback callback);
    void SetActive(bool enabled);
    void SetPeriodNs(int64_t period_ns);
    void OnReport(uint32_t msg_id, const uint8_t* payload, size_t len);

  private:
    struct Sample {
        bool vec3 = false;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float scalar = 0.0f;
        int32_t accuracy = 3;

        bool Same(const Sample& other) const {
            if (vec3 != other.vec3) return false;
            if (vec3) return x == other.x && y == other.y && z == other.z;
            return scalar == other.scalar;
        }
    };

    void Emit(const Sample& sample, int64_t timestamp_ns);

    SscKindSpec spec_;
    ssc::SscUid uid_;
    SensorInfo info_;
    bool continuous_ = false;
    float sample_rate_ = 0.0f;
    float mount_matrix_[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};

    std::atomic<bool> active_{false};
    std::atomic<int64_t> period_ns_{100LL * 1000 * 1000};

    std::mutex mutex_;
    EmitCallback callback_;
    bool have_last_ = false;
    int64_t last_emit_ns_ = 0;
    Sample last_sample_;
};

}  // namespace nabu::sensors
