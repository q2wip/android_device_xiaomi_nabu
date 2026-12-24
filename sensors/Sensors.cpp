/*
 * AIDL Sensors HAL for nabu backed by the Qualcomm Sensor Core (SSC).
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "NabuSensors"

#include "Sensors.h"

#include "DiscoveryPolicy.h"

#include <android-base/logging.h>
#include <sys/system_properties.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

namespace nabu::sensors {

namespace {

using ::aidl::android::hardware::sensors::Event;
using ::aidl::android::hardware::sensors::ISensors;
using ::aidl::android::hardware::sensors::ISensorsCallback;
using ::aidl::android::hardware::sensors::SensorInfo;
using ::aidl::android::hardware::sensors::SensorType;
using ::ndk::ScopedAStatus;
using Clock = std::chrono::steady_clock;

constexpr int kDiscoveryRetryIntervalMs = 1000;
constexpr int kDiscoveryLookupAttemptMs = 1000;
constexpr int kRegistryQueryTimeoutMs = 1000;
constexpr int kKindQueryTimeoutMs = 800;
constexpr int kEmptyResponseConfirmPasses = 3;

int DiscoveryTimeoutMs() {
    char buf[PROP_VALUE_MAX] = {};
    const int len = __system_property_get("vendor.sensors.discovery_timeout_ms", buf);
    if (len <= 0) return 45000;
    int value = std::atoi(buf);
    if (value < 1000) value = 1000;
    if (value > 60000) value = 60000;
    return value;
}

int RemainingMs(Clock::time_point deadline) {
    const auto now = Clock::now();
    if (now >= deadline) return 0;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
    if (ms > 0x7fffffff) return 0x7fffffff;
    return static_cast<int>(ms);
}

long long ElapsedMs(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

void SleepBounded(Clock::time_point deadline, int interval_ms) {
    const int remaining = RemainingMs(deadline);
    if (remaining <= 0) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(std::min(interval_ms, remaining)));
}

void LogDiscoveryMilestone(const std::string& message) {
    LOG(INFO) << message;
    fprintf(stderr, "NabuSensors: %s\n", message.c_str());
    fflush(stderr);
}

void LogDiscoveryError(const std::string& message) {
    LOG(ERROR) << message;
    fprintf(stderr, "NabuSensors: ERROR: %s\n", message.c_str());
    fflush(stderr);
}

ScopedAStatus BadHandle() {
    return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
}

}  // namespace

Sensors::Sensors() = default;

Sensors::~Sensors() {
    stop_recovery_.store(true);
    {
        std::lock_guard<std::mutex> lock(recovery_mutex_);
        recovery_pending_ = true;
    }
    recovery_cv_.notify_all();
    if (recovery_thread_.joinable()) recovery_thread_.join();
    client_.Stop();
    dispatcher_.Shutdown();
}

void Sensors::Initialize() {
    const int timeout_ms = DiscoveryTimeoutMs();
    const auto start = Clock::now();
    const auto deadline = start + std::chrono::milliseconds(timeout_ms);
    const auto& kinds = AllSscKinds();
    DiscoveryRetryPolicy policy(kinds.size(), kEmptyResponseConfirmPasses);

    LogDiscoveryMilestone("nabu Sensors HAL: starting SSC discovery (timeout=" +
                          std::to_string(timeout_ms) + "ms, retry=" +
                          std::to_string(kDiscoveryRetryIntervalMs) + "ms)");

    bool registry_ready = false;
    int attempt = 0;

    while (Clock::now() < deadline) {
        ++attempt;

        if (!client_.Open()) {
            LOG(WARNING) << "SSC QRTR socket unavailable; retrying discovery";
            SleepBounded(deadline, kDiscoveryRetryIntervalMs);
            continue;
        }

        if (!client_.service_ready()) {
            const int remaining = RemainingMs(deadline);
            if (remaining <= 0) break;
            const int lookup_ms = std::min(remaining, kDiscoveryLookupAttemptMs);
            if (!client_.LookupService(lookup_ms)) {
                LOG(INFO) << "waiting for SSC QRTR service 0x190 (attempt " << attempt
                          << "; retry in " << kDiscoveryRetryIntervalMs << "ms)";
                SleepBounded(deadline, kDiscoveryRetryIntervalMs);
                continue;
            }
            LogDiscoveryMilestone("SSC QRTR service 0x190 ready at node " +
                                  std::to_string(client_.service_node()) + " port " +
                                  std::to_string(client_.service_port()));
        }

        if (!registry_ready) {
            std::vector<ssc::SscUid> registry_uids;
            bool responded = false;
            client_.QuerySuid("registry", kRegistryQueryTimeoutMs, &registry_uids, &responded);
            if (!responded) {
                LOG(INFO) << "waiting for SSC registry sensor (hexagonrpcd/SLPI), attempt "
                          << attempt;
                SleepBounded(deadline, kDiscoveryRetryIntervalMs);
                continue;
            }
            registry_ready = true;
            LogDiscoveryMilestone("SSC registry sensor responded");
        }

        bool added_any = false;
        for (size_t i = 0; i < kinds.size(); ++i) {
            if (policy.resolved(i)) continue;
            const auto& spec = kinds[i];
            std::vector<ssc::SscUid> uids;
            bool responded = false;
            const bool query_ok =
                    client_.QuerySuid(spec.data_type, kKindQueryTimeoutMs, &uids, &responded);
            if (!query_ok || !responded) continue;

            if (uids.empty()) {
                const bool unavailable = policy.OnEmptyResponse(i, !sensors_.empty());
                if (unavailable) {
                    LOG(INFO) << "SSC " << spec.data_type << " is not available";
                }
                continue;
            }

            policy.OnPresenceResponse(i);
            const ssc::SscUid target = uids[0];
            ssc::SscAttrResponse attrs;
            if (!client_.QueryAttributes(target, kKindQueryTimeoutMs, &attrs)) {
                LOG(WARNING) << "SSC " << spec.data_type
                             << ": attribute request failed, will retry";
                continue;
            }

            const int32_t handle = static_cast<int32_t>(sensors_.size() + 1);
            auto sensor = std::make_unique<SscSensor>(spec, handle, target, attrs);
            sensor->SetCallback([this](const Event& event, bool wakeup) {
                dispatcher_.PostEvents({event}, wakeup);
            });
            SscSensor* ptr = sensor.get();
            by_handle_[handle] = ptr;
            by_uid_[target] = ptr;
            sensors_.push_back(std::move(sensor));
            policy.MarkResolved(i);
            added_any = true;
            LogDiscoveryMilestone("exposed SSC sensor " + std::string(spec.data_type) +
                                  " handle=" + std::to_string(handle) + " name='" +
                                  ptr->info().name + "'");
        }

        if (!sensors_.empty() && policy.unresolved() == 0) break;

        if (sensors_.empty()) {
            if (attempt <= 3 || attempt % 5 == 0) {
                LOG(INFO) << "waiting for SSC sensors (no sensor yet; attempt " << attempt
                          << "; retry in " << kDiscoveryRetryIntervalMs << "ms)";
            }
        } else if (policy.unresolved() > 0) {
            if (added_any || attempt <= 3 || attempt % 5 == 0) {
                LOG(INFO) << "waiting for SSC sensors (" << (kinds.size() - policy.unresolved())
                          << "/" << kinds.size() << " resolved; retry in "
                          << kDiscoveryRetryIntervalMs << "ms)";
            }
        }
        SleepBounded(deadline, kDiscoveryRetryIntervalMs);
    }

    const long long elapsed_ms = ElapsedMs(start);
    if (sensors_.empty()) {
        LogDiscoveryError("SSC discovery timed out after " + std::to_string(elapsed_ms) +
                          "ms without any sensor");
        return;
    }

    LogDiscoveryMilestone("SSC discovery complete: " + std::to_string(sensors_.size()) +
                          " sensor(s) in " + std::to_string(elapsed_ms) + "ms");
    ssc_available_.store(true);
    client_.SetServiceEventCallback(
            [this](ssc::SscClient::ServiceEvent event) { OnServiceEvent(event); });
    if (!client_.Start([this](const ssc::SscUid& uid, uint32_t msg_id, const uint8_t* payload,
                              size_t len) { OnReport(uid, msg_id, payload, len); })) {
        LogDiscoveryError("failed to start SSC report dispatch thread");
    }
    recovery_thread_ = std::thread(&Sensors::RecoveryLoop, this);
}

void Sensors::OnServiceEvent(ssc::SscClient::ServiceEvent event) {
    if (event == ssc::SscClient::ServiceEvent::kDown) {
        ssc_available_.store(false);
        LogDiscoveryError("SSC service went down; scheduling sensor rediscovery");
    } else {
        LogDiscoveryMilestone("SSC service came back up; scheduling sensor rediscovery");
    }
    // Never call client_.Stop() here: this callback runs on rx_thread_.
    {
        std::lock_guard<std::mutex> lock(recovery_mutex_);
        recovery_pending_ = true;
    }
    recovery_cv_.notify_all();
}

bool Sensors::RediscoverAndRestore() {
    // Stop rx_thread_ and reset the QRTR socket before running synchronous
    // discovery queries so rx_thread_ cannot steal SUID response packets.
    ssc_available_.store(false);
    client_.Stop();

    if (!client_.Open()) return false;
    if (!client_.LookupService(kDiscoveryLookupAttemptMs)) return false;

    std::vector<ssc::SscUid> registry_uids;
    bool responded = false;
    client_.QuerySuid("registry", kRegistryQueryTimeoutMs, &registry_uids, &responded);
    if (!responded) return false;

    std::vector<std::pair<SscSensor*, ssc::SscUid>> updates;
    size_t sensor_count = 0;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        sensor_count = sensors_.size();
    }
    const auto& kinds = AllSscKinds();
    for (const auto& spec : kinds) {
        std::vector<ssc::SscUid> uids;
        const bool kind_ok = client_.QuerySuid(spec.data_type, kKindQueryTimeoutMs, &uids,
                                               &responded);
        if (!kind_ok || !responded || uids.empty()) continue;
        std::lock_guard<std::mutex> lock(state_mutex_);
        for (auto& sensor : sensors_) {
            if (sensor->info().type != spec.android_type) continue;
            updates.emplace_back(sensor.get(), uids[0]);
        }
    }
    if (updates.empty()) return false;
    if (updates.size() < sensor_count) {
        LOG(WARNING) << "SSC rediscovery incomplete: restored " << updates.size() << "/"
                     << sensor_count << " sensor(s), retrying";
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        by_uid_.clear();
        for (const auto& entry : updates) {
            entry.first->SetUid(entry.second);
            by_uid_[entry.second] = entry.first;
        }
    }

    if (!client_.Start([this](const ssc::SscUid& uid, uint32_t msg_id, const uint8_t* payload,
                              size_t len) { OnReport(uid, msg_id, payload, len); })) {
        LogDiscoveryError("failed to restart SSC report dispatch thread");
        return false;
    }

    ssc_available_.store(true);
    for (const auto& entry : updates) {
        SscSensor* sensor = entry.first;
        if (!sensor->active()) continue;
        const bool ok = sensor->continuous()
                                ? client_.EnableContinuous(entry.second, sensor->sample_rate())
                                : client_.EnableOnChange(entry.second);
        if (!ok) {
            LOG(WARNING) << "failed to re-enable SSC sensor handle "
                         << sensor->info().sensorHandle;
        }
    }
    LogDiscoveryMilestone("SSC rediscovery restored " + std::to_string(updates.size()) +
                          " sensor(s)");
    return true;
}

void Sensors::RecoveryLoop() {
    while (!stop_recovery_.load()) {
        {
            std::unique_lock<std::mutex> lock(recovery_mutex_);
            recovery_cv_.wait(lock, [this]() {
                return stop_recovery_.load() || recovery_pending_;
            });
            if (stop_recovery_.load()) break;
            recovery_pending_ = false;
        }
        while (!stop_recovery_.load()) {
            if (RediscoverAndRestore()) break;
            std::unique_lock<std::mutex> lock(recovery_mutex_);
            recovery_cv_.wait_for(lock, std::chrono::milliseconds(kDiscoveryRetryIntervalMs),
                                  [this]() { return stop_recovery_.load(); });
        }
    }
}

SscSensor* Sensors::FindSensorByHandle(int32_t handle) {
    auto it = by_handle_.find(handle);
    return it == by_handle_.end() ? nullptr : it->second;
}

void Sensors::OnReport(const ssc::SscUid& uid, uint32_t msg_id, const uint8_t* payload,
                       size_t len) {
    SscSensor* sensor = nullptr;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        auto it = by_uid_.find(uid);
        if (it == by_uid_.end()) return;
        sensor = it->second;
    }
    sensor->OnReport(msg_id, payload, len);
}

ScopedAStatus Sensors::activate(int32_t in_sensorHandle, bool in_enabled) {
    SscSensor* sensor = FindSensorByHandle(in_sensorHandle);
    if (sensor == nullptr) return BadHandle();
    if (sensor->active() == in_enabled) return ScopedAStatus::ok();

    if (in_enabled) {
        sensor->SetActive(true);
        if (!ssc_available_.load()) {
            LOG(WARNING) << "SSC unavailable; deferring enable for handle " << in_sensorHandle;
            return ScopedAStatus::ok();
        }
        ssc::SscUid uid;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            uid = sensor->uid();
        }
        const bool ok = sensor->continuous()
                                ? client_.EnableContinuous(uid, sensor->sample_rate())
                                : client_.EnableOnChange(uid);
        if (!ok) {
            sensor->SetActive(false);
            LOG(ERROR) << "failed to enable SSC sensor handle " << in_sensorHandle;
            return ScopedAStatus::fromServiceSpecificError(ISensors::ERROR_BAD_VALUE);
        }
        LOG(INFO) << "activated SSC sensor handle " << in_sensorHandle << " ("
                  << sensor->info().name << ")";
    } else {
        sensor->SetActive(false);
        ssc::SscUid uid;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            uid = sensor->uid();
        }
        if (ssc_available_.load() && !client_.Disable(uid)) {
            LOG(WARNING) << "failed to send disable for SSC sensor handle " << in_sensorHandle;
        }
        LOG(INFO) << "deactivated SSC sensor handle " << in_sensorHandle;
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Sensors::batch(int32_t in_sensorHandle, int64_t in_samplingPeriodNs,
                             int64_t /* in_maxReportLatencyNs */) {
    SscSensor* sensor = FindSensorByHandle(in_sensorHandle);
    if (sensor == nullptr) return BadHandle();

    int64_t period_ns = in_samplingPeriodNs;
    const int64_t min_ns = sensor->info().minDelayUs > 0
                                   ? static_cast<int64_t>(sensor->info().minDelayUs) * 1000LL
                                   : 0;
    const int64_t max_ns = sensor->info().maxDelayUs > 0
                                   ? static_cast<int64_t>(sensor->info().maxDelayUs) * 1000LL
                                   : 0;
    if (min_ns > 0 && period_ns < min_ns) period_ns = min_ns;
    if (max_ns > 0 && period_ns > max_ns) period_ns = max_ns;
    if (period_ns <= 0) period_ns = 100LL * 1000 * 1000;
    sensor->SetPeriodNs(period_ns);
    return ScopedAStatus::ok();
}

ScopedAStatus Sensors::configDirectReport(int32_t /* in_sensorHandle */,
                                          int32_t /* in_channelHandle */,
                                          ISensors::RateLevel /* in_rate */,
                                          int32_t* _aidl_return) {
    if (_aidl_return != nullptr) *_aidl_return = 0;
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ScopedAStatus Sensors::flush(int32_t in_sensorHandle) {
    SscSensor* sensor = FindSensorByHandle(in_sensorHandle);
    if (sensor == nullptr) return BadHandle();
    if (!sensor->active()) {
        return ScopedAStatus::fromServiceSpecificError(ISensors::ERROR_BAD_VALUE);
    }
    if ((sensor->info().flags & SensorInfo::SENSOR_FLAG_BITS_ONE_SHOT_MODE) != 0) {
        return ScopedAStatus::fromServiceSpecificError(ISensors::ERROR_BAD_VALUE);
    }

    Event event;
    event.sensorHandle = sensor->info().sensorHandle;
    event.sensorType = SensorType::META_DATA;
    event.timestamp = 0;
    Event::EventPayload::MetaData meta;
    meta.what = Event::EventPayload::MetaData::MetaDataEventType::META_DATA_FLUSH_COMPLETE;
    event.payload.set<Event::EventPayload::Tag::meta>(meta);
    dispatcher_.PostEvents({event}, sensor->is_wake_up());
    return ScopedAStatus::ok();
}

ScopedAStatus Sensors::getSensorsList(std::vector<SensorInfo>* _aidl_return) {
    _aidl_return->clear();
    for (const auto& sensor : sensors_) {
        _aidl_return->push_back(sensor->info());
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Sensors::initialize(
        const ::aidl::android::hardware::common::fmq::MQDescriptor<
                Event, ::aidl::android::hardware::common::fmq::SynchronizedReadWrite>&
                in_eventQueueDescriptor,
        const ::aidl::android::hardware::common::fmq::MQDescriptor<
                int32_t, ::aidl::android::hardware::common::fmq::SynchronizedReadWrite>&
                in_wakeLockDescriptor,
        const std::shared_ptr<ISensorsCallback>& in_sensorsCallback) {
    std::lock_guard<std::mutex> lock(initialize_mutex_);
    LOG(INFO) << "initialize()";
    if (!in_sensorsCallback) {
        LOG(ERROR) << "initialize(): null callback";
        return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    for (auto& sensor : sensors_) {
        if (sensor->active()) {
            sensor->SetActive(false);
            client_.Disable(sensor->uid());
        }
    }
    callback_ = in_sensorsCallback;
    if (!dispatcher_.Initialize(in_eventQueueDescriptor, in_wakeLockDescriptor)) {
        return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Sensors::injectSensorData(const Event& in_event) {
    if (in_event.sensorType == SensorType::ADDITIONAL_INFO) {
        return ScopedAStatus::ok();
    }
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ScopedAStatus Sensors::registerDirectChannel(
        const ISensors::SharedMemInfo& /* in_mem */, int32_t* _aidl_return) {
    if (_aidl_return != nullptr) *_aidl_return = 0;
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ScopedAStatus Sensors::setOperationMode(ISensors::OperationMode in_mode) {
    if (in_mode != ISensors::OperationMode::NORMAL) {
        return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Sensors::unregisterDirectChannel(int32_t /* in_channelHandle */) {
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

}  // namespace nabu::sensors
