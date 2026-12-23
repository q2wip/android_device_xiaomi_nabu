// SPDX-License-Identifier: Apache-2.0
#include <aidl/android/hardware/thermal/BnThermal.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <dirent.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

using namespace aidl::android::hardware::thermal;
using ndk::ScopedAStatus;
using Type = TemperatureType;
using Level = ThrottlingSeverity;
using Callback = std::shared_ptr<IThermalChangedCallback>;

namespace {
std::string readText(const std::string& path) {
    std::string s;
    if (!android::base::ReadFileToString(path, &s)) return {};
    return android::base::Trim(s);
}

float readCelsius(const std::string& path) {
    int value;
    if (!android::base::ParseInt(readText(path), &value, -273150, 250000)) return NAN;
    return value / 1000.f;
}

bool readInt(const std::string& path, int* value) {
    return android::base::ParseInt(readText(path), value);
}

bool isBclType(Type type) {
    return type == Type::BCL_VOLTAGE || type == Type::BCL_CURRENT ||
           type == Type::BCL_PERCENTAGE;
}

// AIDL BCL_CURRENT is in mA.  The fuel gauge exposes current_now in uA.
float readBatteryCurrentMa() {
    int ua;
    if (!readInt("/sys/class/power_supply/battery/current_now", &ua)) return NAN;
    return (ua < 0 ? -ua : ua) / 1000.f;
}

Type classify(const std::string& name) {
    if (name == "battery") return Type::BATTERY;
    if (name == "gpu-top-thermal") return Type::GPU;
    if (name == "modem-thermal") return Type::MODEM;
    if (name.rfind("cpu", 0) == 0 || name.rfind("cluster", 0) == 0) return Type::CPU;
    if (name == "aoss0-thermal" || name == "aoss1-thermal" || name == "mem-thermal")
        return Type::SOC;
    if (name.rfind("pm8150b-bcl-lvl", 0) == 0) return Type::BCL_CURRENT;
    if (name.rfind("pm8150b-ibat-lvl", 0) == 0) return Type::BCL_CURRENT;
    if (name.rfind("pm8150b-vbat-lvl", 0) == 0) return Type::BCL_VOLTAGE;
    if (name == "soc") return Type::BCL_PERCENTAGE;
    return Type::UNKNOWN;
}

CoolingType classifyCooling(const std::string& name) {
    if (name.rfind("cpufreq", 0) == 0) return CoolingType::CPU;
    if (name.find("gpu") != std::string::npos || name.rfind("devfreq", 0) == 0)
        return CoolingType::GPU;
    if (name.find("wifi") != std::string::npos || name.find("ath10k") != std::string::npos ||
        name.find("wlan") != std::string::npos)
        return CoolingType::COMPONENT;
    if (name.find("battery") != std::string::npos || name.find("bms") != std::string::npos)
        return CoolingType::BATTERY;
    if (name.find("modem") != std::string::npos) return CoolingType::MODEM;
    if (name.find("camera") != std::string::npos) return CoolingType::COMPONENT;
    return CoolingType::COMPONENT;
}

struct Zone {
    std::string path;
    TemperatureThreshold limits;
    bool bclStatusOnly = false;
    bool bclLow = false;
    int bclLevel = 0;

    explicit Zone(std::string dir) : path(std::move(dir)) {
        limits.name = readText(path + "type");
        limits.type = classify(limits.name);
        constexpr size_t count = static_cast<size_t>(Level::SHUTDOWN) + 1;
        limits.hotThrottlingThresholds.assign(count, NAN);
        limits.coldThrottlingThresholds.assign(count, NAN);
        bclStatusOnly = limits.name.rfind("pm8150b-bcl-lvl", 0) == 0;
        bclLow = limits.type == Type::BCL_PERCENTAGE || limits.type == Type::BCL_VOLTAGE;
        if (bclStatusOnly && !limits.name.empty()) {
            char level = limits.name.back();
            if (level >= '0' && level <= '9') bclLevel = level - '0';
        }
        std::vector<float> passive;
        for (int i = 0; i < 32; ++i) {
            auto base = path + "trip_point_" + std::to_string(i);
            auto kind = readText(base + "_type");
            if (kind.empty()) break;
            int raw;
            if (!readInt(base + "_temp", &raw) || raw <= 0) continue;
            if (isBclType(limits.type)) {
                if (bclStatusOnly || kind != "passive") continue;
                float threshold = raw;
                if (limits.type == Type::BCL_PERCENTAGE) {
                    // bcl_soc reports depletion (100 - capacity); expose remaining %.
                    threshold = 100 - raw;
                    if (threshold < 0 || threshold > 100) continue;
                }
                if (bclLow)
                    limits.coldThrottlingThresholds[static_cast<size_t>(Level::SEVERE)] =
                            threshold;
                else
                    limits.hotThrottlingThresholds[static_cast<size_t>(Level::SEVERE)] =
                            threshold;
                continue;
            }
            float t = raw / 1000.f;
            if (kind == "passive") passive.push_back(t);
            if (kind == "critical")
                limits.hotThrottlingThresholds[static_cast<size_t>(Level::SHUTDOWN)] = t;
        }
        std::sort(passive.begin(), passive.end());
        for (size_t i = 0; i < std::min<size_t>(2, passive.size()); ++i)
            limits.hotThrottlingThresholds[static_cast<size_t>(Level::LIGHT) + i] = passive[i];
    }

    Temperature sample() const {
        Temperature t;
        t.type = limits.type;
        t.name = limits.name;
        t.throttlingStatus = Level::NONE;
        if (limits.type == Type::BCL_CURRENT && bclStatusOnly) {
            int raw;
            t.value = readBatteryCurrentMa();
            if (readInt(path + "temp", &raw) && raw != 0) {
                static constexpr Level levels[] = {Level::LIGHT, Level::MODERATE,
                                                   Level::SEVERE};
                t.throttlingStatus =
                        levels[std::min(std::max(bclLevel, 0), 2)];
            }
            return t;
        }
        int raw;
        if (!readInt(path + "temp", &raw)) {
            t.value = NAN;
            return t;
        }
        if (limits.type == Type::BCL_PERCENTAGE) {
            t.value = 100 - raw;
            for (size_t i = 1; i < limits.coldThrottlingThresholds.size(); ++i)
                if (std::isfinite(limits.coldThrottlingThresholds[i]) &&
                    t.value <= limits.coldThrottlingThresholds[i])
                    t.throttlingStatus = static_cast<Level>(i);
            return t;
        }
        if (limits.type == Type::BCL_CURRENT || limits.type == Type::BCL_VOLTAGE) {
            t.value = raw;
            for (size_t i = 1; i < limits.hotThrottlingThresholds.size(); ++i) {
                if (bclLow && std::isfinite(limits.coldThrottlingThresholds[i]) &&
                    t.value <= limits.coldThrottlingThresholds[i])
                    t.throttlingStatus = static_cast<Level>(i);
                if (!bclLow && std::isfinite(limits.hotThrottlingThresholds[i]) &&
                    t.value >= limits.hotThrottlingThresholds[i])
                    t.throttlingStatus = static_cast<Level>(i);
            }
            return t;
        }
        t.value = raw / 1000.f;
        for (size_t i = 1; i < limits.hotThrottlingThresholds.size(); ++i)
            if (t.value >= limits.hotThrottlingThresholds[i])
                t.throttlingStatus = static_cast<Level>(i);
        return t;
    }
};

class Thermal final : public BnThermal {
    std::map<std::string, Zone> zones;
    std::mutex lock;
    struct Watch {
        Callback cb;
        std::optional<Type> type;
        std::map<std::string, Level> last;
    };
    std::vector<Watch> watches;

    ScopedAStatus add(const Callback& cb, std::optional<Type> type) {
        if (!cb) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        std::lock_guard guard(lock);
        for (const auto& w : watches)
            if (w.cb->asBinder() == cb->asBinder())
                return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        watches.push_back({cb, type, {}});
        return ScopedAStatus::ok();
    }

  public:
    Thermal() {
        const std::string root = "/sys/class/thermal/";
        DIR* d = opendir(root.c_str());
        if (!d) return;
        while (auto* entry = readdir(d)) {
            if (!android::base::StartsWith(entry->d_name, "thermal_zone")) continue;
            Zone zone(root + entry->d_name + "/");
            auto name = zone.limits.name;
            if (!name.empty() && zone.limits.type != Type::UNKNOWN)
                zones.emplace(name, std::move(zone));
        }
        closedir(d);
        LOG(INFO) << "nabu thermal zones: " << zones.size();
    }

    ScopedAStatus getCoolingDevices(std::vector<CoolingDevice>* out) override {
        out->clear();
        const std::string root = "/sys/class/thermal/";
        DIR* d = opendir(root.c_str());
        if (!d) return ScopedAStatus::ok();
        while (auto* entry = readdir(d)) {
            if (!android::base::StartsWith(entry->d_name, "cooling_device")) continue;
            const std::string dir = root + entry->d_name + "/";
            const std::string typeName = readText(dir + "type");
            int cur = 0;
            if (typeName.empty() || !android::base::ParseInt(readText(dir + "cur_state"), &cur))
                continue;
            CoolingDevice cd{};
            cd.type = classifyCooling(typeName);
            cd.name = typeName;
            cd.value = cur;
            out->push_back(std::move(cd));
        }
        closedir(d);
        return ScopedAStatus::ok();
    }
    ScopedAStatus getCoolingDevicesWithType(CoolingType type, std::vector<CoolingDevice>* out) override {
        std::vector<CoolingDevice> all;
        getCoolingDevices(&all);
        out->clear();
        for (auto& cd : all)
            if (cd.type == type) out->push_back(std::move(cd));
        return ScopedAStatus::ok();
    }
    ScopedAStatus getTemperatures(std::vector<Temperature>* out) override {
        out->clear();
        for (const auto& item : zones) {
            auto t = item.second.sample();
            if (std::isfinite(t.value) || isBclType(t.type)) out->push_back(t);
        }
        if (out->empty()) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        return ScopedAStatus::ok();
    }
    ScopedAStatus getTemperaturesWithType(Type type, std::vector<Temperature>* out) override {
        out->clear();
        for (const auto& item : zones) {
            if (item.second.limits.type != type) continue;
            auto t = item.second.sample();
            if (std::isfinite(t.value) || isBclType(t.type)) out->push_back(t);
        }
        return ScopedAStatus::ok();
    }
    ScopedAStatus getTemperatureThresholds(std::vector<TemperatureThreshold>* out) override {
        out->clear();
        for (const auto& item : zones) out->push_back(item.second.limits);
        return ScopedAStatus::ok();
    }
    ScopedAStatus getTemperatureThresholdsWithType(
            Type type, std::vector<TemperatureThreshold>* out) override {
        out->clear();
        for (const auto& item : zones)
            if (item.second.limits.type == type) out->push_back(item.second.limits);
        return ScopedAStatus::ok();
    }
    ScopedAStatus registerThermalChangedCallback(const Callback& cb) override {
        return add(cb, std::nullopt);
    }
    ScopedAStatus registerThermalChangedCallbackWithType(const Callback& cb, Type type) override {
        return add(cb, type);
    }
    ScopedAStatus unregisterThermalChangedCallback(const Callback& cb) override {
        if (!cb) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        std::lock_guard guard(lock);
        for (auto it = watches.begin(); it != watches.end(); ++it) {
            if (it->cb->asBinder() == cb->asBinder()) {
                watches.erase(it);
                return ScopedAStatus::ok();
            }
        }
        return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    void poll() {
        std::vector<Temperature> values;
        if (!getTemperatures(&values).isOk()) return;
        std::vector<std::pair<Callback, Temperature>> pending;
        {
            std::lock_guard guard(lock);
            for (auto& w : watches) {
                for (const auto& t : values) {
                    if (w.type && *w.type != t.type) continue;
                    auto old = w.last.find(t.name);
                    if (old != w.last.end() && old->second == t.throttlingStatus) continue;
                    w.last[t.name] = t.throttlingStatus;
                    pending.emplace_back(w.cb, t);
                }
            }
        }
        for (const auto& [cb, t] : pending)
            if (cb->notifyThrottling(t).getStatus() == STATUS_DEAD_OBJECT)
                (void)unregisterThermalChangedCallback(cb);
    }
};
}  // namespace

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(3);
    auto hal = ndk::SharedRefBase::make<Thermal>();
    const std::string name = std::string(IThermal::descriptor) + "/default";
    if (AServiceManager_addService(hal->asBinder().get(), name.c_str()) != STATUS_OK) return 1;
    ABinderProcess_startThreadPool();
    for (;;) {
        hal->poll();
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
}
