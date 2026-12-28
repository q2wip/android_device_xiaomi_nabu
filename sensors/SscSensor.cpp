/*
 * One Qualcomm Sensor Core (SSC) sensor exposed through AIDL.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "NabuSensors"

#include "SscSensor.h"

#include <aidl/android/hardware/sensors/SensorStatus.h>
#include <android-base/logging.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <time.h>

namespace nabu::sensors {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr int64_t kNsPerSecond = 1000LL * 1000 * 1000;
constexpr int64_t kDefaultPeriodNs = 100LL * 1000 * 1000;

const std::vector<SscKindSpec> kKinds = {
        {SscKind::kAccelerometer,
         "accel",
         "Accelerometer",
         SensorType::ACCELEROMETER,
         true,
         false,
         false,
         4.0f * 9.80665f,
         0.001f,
         0.15f,
         10 * 1000,
         1000 * 1000},
        {SscKind::kGyroscope,
         "gyro",
         "Gyroscope",
         SensorType::GYROSCOPE,
         true,
         false,
         false,
         2000.0f * kPi / 180.0f,
         0.001f,
         1.0f,
         10 * 1000,
         1000 * 1000},
        {SscKind::kMagnetometer,
         "mag",
         "Magnetometer",
         SensorType::MAGNETIC_FIELD,
         true,
         false,
         false,
         4900.0f,
         0.1f,
         0.5f,
         20 * 1000,
         1000 * 1000},
        {SscKind::kLight,
         "ambient_light",
         "Light",
         SensorType::LIGHT,
         false,
         true,
         false,
         10000.0f,
         1.0f,
         0.1f,
         0,
         1000 * 1000},
        {SscKind::kProximity,
         "proximity",
         "Proximity",
         SensorType::PROXIMITY,
         false,
         true,
         true,
         5.0f,
         5.0f,
         0.1f,
         0,
         1000 * 1000},
        {SscKind::kOrientation,
         "rotv",
         "Orientation",
         SensorType::ORIENTATION,
         true,
         false,
         false,
         360.0f,
         1.0f,
         1.0f,
         10 * 1000,
         1000 * 1000},
        {SscKind::kPickup,
         "pickup",
         "Pick Up",
         static_cast<SensorType>(0x01fa265c),  // Xiaomi private pickup sensor
         false,
         true,
         true,
         2.0f,
         1.0f,
         0.15f,
         0,
         1000 * 1000},
};

const ssc::SscAttr* FindAttr(const ssc::SscAttrResponse& attrs, int32_t id) {
    for (const auto& attr : attrs.attributes) {
        if (attr.id == id) return &attr;
    }
    return nullptr;
}

int64_t GetBootTimeNs() {
    struct timespec ts = {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * kNsPerSecond + ts.tv_nsec;
}

int32_t ClampAccuracy(int32_t value) {
    return std::max(0, std::min(3, value));
}

}  // namespace

const std::vector<SscKindSpec>& AllSscKinds() {
    return kKinds;
}

const SscKindSpec& SpecFor(SscKind kind) {
    for (const auto& spec : kKinds) {
        if (spec.kind == kind) return spec;
    }
    return kKinds[0];
}

SscSensor::SscSensor(const SscKindSpec& spec, int32_t handle, const ssc::SscUid& uid,
                     const ssc::SscAttrResponse& attrs)
    : spec_(spec), uid_(uid) {
    info_.sensorHandle = handle;
    info_.type = spec_.android_type;
    info_.version = 1;
    info_.maxRange = spec_.default_max_range;
    info_.resolution = spec_.default_resolution;
    info_.power = spec_.default_power;
    info_.minDelayUs = spec_.default_min_delay_us;
    info_.maxDelayUs = spec_.default_max_delay_us;
    info_.flags = 0;
    if (spec_.default_on_change) info_.flags |= SensorInfo::SENSOR_FLAG_BITS_ON_CHANGE_MODE;
    if (spec_.default_wake_up) info_.flags |= SensorInfo::SENSOR_FLAG_BITS_WAKE_UP;

    std::string attr_name;
    std::string attr_vendor;
    if (const auto* attr = FindAttr(attrs, ssc::kAttrName)) {
        if (!attr->strings.empty()) attr_name = attr->strings[0];
    }
    if (const auto* attr = FindAttr(attrs, ssc::kAttrVendor)) {
        if (!attr->strings.empty()) attr_vendor = attr->strings[0];
    }

    bool on_change = spec_.default_on_change;
    bool have_stream_type = false;
    if (const auto* attr = FindAttr(attrs, ssc::kAttrStreamType)) {
        if (!attr->integers.empty()) {
            on_change = attr->integers[0] == ssc::kStreamTypeOnChange;
            have_stream_type = true;
        }
    }
    if (!have_stream_type) {
        LOG(INFO) << "SSC " << spec_.data_type
                  << ": stream-type attribute missing, using default "
                  << (on_change ? "on-change" : "continuous");
    }
    continuous_ = !on_change;
    info_.flags &= ~SensorInfo::SENSOR_FLAG_BITS_MASK_REPORTING_MODE;
    if (on_change) info_.flags |= SensorInfo::SENSOR_FLAG_BITS_ON_CHANGE_MODE;
    if (spec_.default_wake_up) info_.flags |= SensorInfo::SENSOR_FLAG_BITS_WAKE_UP;

    float sample_rate = 0.0f;
    if (const auto* attr = FindAttr(attrs, ssc::kAttrSampleRate)) {
        for (float rate : attr->floats) {
            if (rate > 0.0f) {
                sample_rate = std::max(sample_rate, std::min(rate, 200.0f));
            }
        }
    }
    if (continuous_ && sample_rate <= 0.0f) {
        LOG(WARNING) << "SSC " << spec_.data_type
                     << ": sample-rate attribute missing, using 100 Hz";
        sample_rate = 100.0f;
    }
    sample_rate_ = sample_rate;

    if (continuous_) {
        info_.minDelayUs = std::max(static_cast<int32_t>(1000000.0f / sample_rate_), 5000);
        info_.maxDelayUs = std::max(1000 * 1000, info_.minDelayUs);
    } else {
        info_.minDelayUs = 0;
        info_.maxDelayUs = 1000 * 1000;
    }

    if (const auto* attr = FindAttr(attrs, ssc::kAttrMountMatrix)) {
        if (attr->floats.size() >= 9) {
            float sum = 0.0f;
            for (size_t i = 0; i < 9; i++) {
                mount_matrix_[i] = attr->floats[i];
                sum += mount_matrix_[i];
            }
            if (sum == 0.0f) {
                const float identity[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
                std::memcpy(mount_matrix_, identity, sizeof(mount_matrix_));
                LOG(WARNING) << "SSC " << spec_.data_type
                             << ": mount matrix is all zero, using identity";
            }
        }
    }

    info_.name = attr_name.empty() ? std::string("SSC ") + spec_.label
                                   : attr_name + " " + spec_.label;
    info_.vendor = attr_vendor.empty() ? "Qualcomm" : attr_vendor;
    info_.typeAsString = spec_.kind == SscKind::kPickup ? "xiaomi.sensor.pickup" : "";
    info_.requiredPermission = "";
    info_.fifoReservedEventCount = 0;
    info_.fifoMaxEventCount = 0;

    LOG(INFO) << "SSC " << spec_.data_type << ": uid=" << std::hex << uid_.high << ":"
              << uid_.low << std::dec << " name='" << attr_name << "' vendor='" << attr_vendor
              << "' stream=" << (continuous_ ? "continuous" : "on-change")
              << " sample_rate=" << sample_rate_ << " Hz"
              << " minDelayUs=" << info_.minDelayUs;
}

bool SscSensor::is_wake_up() const {
    return (info_.flags & SensorInfo::SENSOR_FLAG_BITS_WAKE_UP) != 0;
}

void SscSensor::SetCallback(EmitCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    callback_ = std::move(callback);
}

void SscSensor::SetActive(bool enabled) {
    if (!enabled) active_.store(false);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (enabled) {
            have_last_ = false;
            last_emit_ns_ = 0;
        }
    }
    if (enabled) active_.store(true);
}

void SscSensor::SetPeriodNs(int64_t period_ns) {
    period_ns_.store(period_ns > 0 ? period_ns : kDefaultPeriodNs);
}

void SscSensor::OnReport(uint32_t msg_id, const uint8_t* payload, size_t len) {
    if (!active_.load() || payload == nullptr) return;

    Sample sample;
    switch (spec_.kind) {
        case SscKind::kAccelerometer:
        case SscKind::kGyroscope:
        case SscKind::kMagnetometer: {
            if (msg_id != ssc::kMsgReportMeasurement) return;
            std::vector<float> values;
            int32_t accuracy = 0;
            if (!ssc::DecodeFloatList(payload, len, &values, &accuracy) || values.size() < 3) {
                return;
            }
            float x = values[0];
            float y = values[1];
            float z = values[2];
            if (spec_.kind == SscKind::kAccelerometer) {
                const float mx = mount_matrix_[0] * x + mount_matrix_[1] * y + mount_matrix_[2] * z;
                const float my = mount_matrix_[3] * x + mount_matrix_[4] * y + mount_matrix_[5] * z;
                const float mz = mount_matrix_[6] * x + mount_matrix_[7] * y + mount_matrix_[8] * z;
                x = mx;
                y = my;
                z = mz;
            }
            sample.vec3 = true;
            sample.x = x;
            sample.y = y;
            sample.z = z;
            sample.accuracy = ClampAccuracy(accuracy);
            break;
        }
        case SscKind::kPickup: {
            if (msg_id != ssc::kMsgReportMeasurementPickup) return;
            std::vector<float> values;
            int32_t accuracy = 0;
            if (!ssc::DecodeFloatList(payload, len, &values, &accuracy) || values.size() != 3 ||
                (values[0] != 1.0f && values[0] != 2.0f)) {
                return;
            }
            // Forward put-down (2) too, so on-change can deliver the next lift (1).
            sample.scalar = values[0];
            sample.accuracy = ClampAccuracy(accuracy);
            break;
        }
        case SscKind::kLight: {
            if (msg_id != ssc::kMsgReportMeasurement) return;
            std::vector<float> values;
            int32_t accuracy = 0;
            if (!ssc::DecodeFloatList(payload, len, &values, &accuracy) || values.empty()) return;
            if (values[0] < 0.0f) return;
            sample.vec3 = false;
            sample.scalar = values[0];
            sample.accuracy = ClampAccuracy(accuracy);
            break;
        }
        case SscKind::kProximity: {
            bool near = false;
            if (msg_id == ssc::kMsgReportMeasurementProximity) {
                if (!ssc::DecodeProximity(payload, len, false, &near)) return;
            } else if (msg_id == ssc::kMsgReportMeasurement) {
                if (!ssc::DecodeProximity(payload, len, true, &near)) return;
            } else {
                return;
            }
            sample.vec3 = false;
            sample.scalar = near ? 0.0f : 5.0f;
            sample.accuracy = 3;
            break;
        }
        case SscKind::kOrientation: {
            if (msg_id != ssc::kMsgReportMeasurement) return;
            std::vector<float> rotation;
            int32_t accuracy = 0;
            if (!ssc::DecodeFloatList(payload, len, &rotation, &accuracy) ||
                rotation.size() < 4) {
                return;
            }
            const float x = rotation[0];
            const float y = rotation[1];
            const float z = rotation[2];
            const float w = rotation[3];
            // Convert unit quaternion (x, y, z, w) to Android SensorManager.getOrientation
            // angles in degrees: azimuth [0, 360), pitch [-90, 90], roll [-180, 180].
            const float r1 = 2.0f * (x * y - w * z);
            const float r4 = 1.0f - 2.0f * (x * x + z * z);
            const float r6 = 2.0f * (x * z - w * y);
            const float r7 = std::max(-1.0f, std::min(1.0f, 2.0f * (y * z + w * x)));
            const float r8 = 1.0f - 2.0f * (x * x + y * y);
            float azimuth = std::atan2(r1, r4) * 180.0f / kPi;
            if (azimuth < 0.0f) azimuth += 360.0f;
            const float pitch = std::asin(-r7) * 180.0f / kPi;
            const float roll = std::atan2(-r6, r8) * 180.0f / kPi;
            sample.vec3 = true;
            sample.x = azimuth;
            sample.y = pitch;
            sample.z = roll;
            sample.accuracy = 3;
            break;
        }
    }

    Emit(sample, GetBootTimeNs());
}

void SscSensor::Emit(const Sample& sample, int64_t timestamp_ns) {
    EmitCallback callback;
    bool first_event = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!active_.load()) return;
        if (continuous_) {
            const int64_t period = period_ns_.load();
            if (last_emit_ns_ != 0 && timestamp_ns - last_emit_ns_ < period - period / 10) {
                return;
            }
        } else if (have_last_ && sample.Same(last_sample_)) {
            return;
        }
        first_event = !have_last_;
        last_emit_ns_ = timestamp_ns;
        last_sample_ = sample;
        have_last_ = true;
        callback = callback_;
    }
    if (!callback) return;
    if (first_event) {
        if (sample.vec3) {
            LOG(INFO) << "first sample " << info_.name << ": x=" << sample.x
                      << " y=" << sample.y << " z=" << sample.z
                      << " accuracy=" << sample.accuracy;
        } else {
            LOG(INFO) << "first sample " << info_.name << ": value=" << sample.scalar
                      << " accuracy=" << sample.accuracy;
        }
    }

    Event event;
    event.sensorHandle = info_.sensorHandle;
    event.sensorType = info_.type;
    event.timestamp = timestamp_ns;
    if (spec_.kind == SscKind::kPickup) {
        // The AIDL converter reads the data union member for private sensor types.
        Event::EventPayload::Data data{};
        data.values[0] = sample.scalar;
        event.payload.set<Event::EventPayload::Tag::data>(data);
    } else if (sample.vec3) {
        Event::EventPayload::Vec3 vec3;
        vec3.x = sample.x;
        vec3.y = sample.y;
        vec3.z = sample.z;
        vec3.status = static_cast<::aidl::android::hardware::sensors::SensorStatus>(
                std::max(0, std::min(3, sample.accuracy)));
        event.payload.set<Event::EventPayload::Tag::vec3>(vec3);
    } else {
        event.payload.set<Event::EventPayload::Tag::scalar>(sample.scalar);
    }
    callback(event, is_wake_up());
}

}  // namespace nabu::sensors
