/*
 * Small diagnostics tool for the nabu SSC sensors path.
 *
 * Talks to the SLPI SSC service directly over QMI/QRTR, lists discovered
 * sensors/attributes and prints real measurement samples for a few seconds.
 * Useful to verify sensors independently of the Android sensorservice.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "NabuSscProbe"

#include <android-base/logging.h>

#include <chrono>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "SscClient.h"
#include "SscWire.h"

namespace {

using namespace nabu::ssc;

struct ProbeKind {
    const char* data_type;
    const char* label;
};

const ProbeKind kProbeKinds[] = {
        {"registry", "Registry"},
        {"accel", "Accelerometer"},
        {"gyro", "Gyroscope"},
        {"mag", "Magnetometer"},
        {"ambient_light", "Light"},
        {"proximity", "Proximity"},
        {"rotv", "Orientation"},
};

std::string FirstString(const SscAttrResponse& attrs, int32_t id) {
    for (const auto& attr : attrs.attributes) {
        if (attr.id == id && !attr.strings.empty()) return attr.strings[0];
    }
    return {};
}

float FirstPositiveFloat(const SscAttrResponse& attrs, int32_t id) {
    for (const auto& attr : attrs.attributes) {
        if (attr.id != id) continue;
        for (float value : attr.floats) {
            if (value > 0.0f) return value;
        }
    }
    return 0.0f;
}

bool FirstInteger(const SscAttrResponse& attrs, int32_t id, uint64_t* out) {
    for (const auto& attr : attrs.attributes) {
        if (attr.id == id && !attr.integers.empty()) {
            *out = attr.integers[0];
            return true;
        }
    }
    return false;
}

}  // namespace

int main(int /* argc */, char** argv) {
    ::android::base::InitLogging(argv);
    LOG(INFO) << "SSC probe starting";

    SscClient client;
    if (!client.Open()) return 1;
    if (!client.LookupService(15000)) {
        LOG(ERROR) << "SSC QRTR service 0x190 not found";
        return 2;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    bool registry_ready = false;
    while (std::chrono::steady_clock::now() < deadline) {
        std::vector<SscUid> uids;
        bool responded = false;
        client.QuerySuid("registry", 1000, &uids, &responded);
        if (responded) {
            registry_ready = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    if (!registry_ready) {
        LOG(ERROR) << "SSC registry sensor did not respond";
        return 3;
    }
    LOG(INFO) << "SSC registry ready";

    struct Active {
        SscUid uid;
        const char* label;
        bool continuous;
        float sample_rate;
    };
    std::vector<Active> active;
    std::map<SscUid, std::string> names;

    for (const auto& kind : kProbeKinds) {
        if (std::string(kind.data_type) == "registry") continue;
        std::vector<SscUid> uids;
        bool responded = false;
        client.QuerySuid(kind.data_type, 1000, &uids, &responded);
        if (!responded) {
            LOG(WARNING) << kind.data_type << ": no SUID response";
            continue;
        }
        if (uids.empty()) {
            LOG(INFO) << kind.data_type << ": not available";
            continue;
        }
        const SscUid uid = uids[0];
        names[uid] = kind.label;
        SscAttrResponse attrs;
        if (!client.QueryAttributes(uid, 1000, &attrs)) {
            LOG(WARNING) << kind.data_type << ": no attribute response";
            continue;
        }
        uint64_t stream_type = 0;
        const bool have_stream = FirstInteger(attrs, kAttrStreamType, &stream_type);
        const bool continuous = have_stream ? (stream_type == kStreamTypeContinuous) : true;
        float sample_rate = FirstPositiveFloat(attrs, kAttrSampleRate);
        if (continuous && sample_rate <= 0.0f) sample_rate = 100.0f;
        LOG(INFO) << kind.data_type << ": uid=" << std::hex << uid.high << ":" << uid.low
                  << std::dec << " name='" << FirstString(attrs, kAttrName) << "' vendor='"
                  << FirstString(attrs, kAttrVendor) << "' stream="
                  << (continuous ? "continuous" : "on-change")
                  << " sample_rate=" << sample_rate;
        active.push_back({uid, kind.label, continuous, sample_rate});
    }

    if (active.empty()) {
        LOG(ERROR) << "no sensors discovered";
        return 4;
    }

    if (!client.Start([&names](const SscUid& uid, uint32_t msg_id, const uint8_t* payload,
                               size_t len) {
            auto it = names.find(uid);
            if (it == names.end()) return;
            std::vector<float> values;
            int32_t accuracy = 0;
            if (msg_id == kMsgReportMeasurementProximity) {
                bool near = false;
                if (DecodeProximity(payload, len, false, &near)) {
                    LOG(INFO) << it->second << ": proximity " << (near ? "near" : "far");
                }
                return;
            }
            if (it->second == "Proximity" && msg_id == kMsgReportMeasurement) {
                bool near = false;
                if (DecodeProximity(payload, len, true, &near)) {
                    LOG(INFO) << it->second << ": proximity " << (near ? "near" : "far");
                }
                return;
            }
            if (msg_id != kMsgReportMeasurement) return;
            if (!DecodeFloatList(payload, len, &values, &accuracy)) return;
            if (values.empty()) return;
            if (it->second == "Light") {
                LOG(INFO) << "Light: " << values[0] << " lux (accuracy=" << accuracy << ")";
            } else if (values.size() >= 3) {
                LOG(INFO) << it->second << ": " << values[0] << ", " << values[1] << ", "
                          << values[2] << " (accuracy=" << accuracy << ")";
            }
        })) {
        LOG(ERROR) << "failed to start SSC receive thread";
        return 5;
    }

    for (const auto& sensor : active) {
        const bool ok = sensor.continuous ? client.EnableContinuous(sensor.uid, sensor.sample_rate)
                                          : client.EnableOnChange(sensor.uid);
        LOG(INFO) << "enable " << sensor.label << " -> " << (ok ? "sent" : "failed");
    }

    std::this_thread::sleep_for(std::chrono::seconds(5));

    for (const auto& sensor : active) {
        client.Disable(sensor.uid);
    }
    client.Stop();
    LOG(INFO) << "SSC probe done";
    return 0;
}
