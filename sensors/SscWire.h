/*
 * Minimal Qualcomm Sensor Core (SSC) wire protocol helpers for nabu.
 *
 * Implements the small subset of QMI (service 0x190, SNS client) and
 * protobuf wire format used by the SSC sensor service, matching the
 * messages documented/reverse-engineered by the mainline libssc project.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nabu::ssc {

// QMI over QRTR identifiers.
constexpr uint16_t kQmiServiceSsc = 0x0190;
constexpr uint8_t kQmiTypeRequest = 0x00;
constexpr uint8_t kQmiTypeResponse = 0x02;
constexpr uint8_t kQmiTypeIndication = 0x04;

constexpr uint16_t kQmiMsgSscControl = 0x0020;
constexpr uint16_t kQmiMsgSscReportSmall = 0x0021;
constexpr uint16_t kQmiMsgSscReportLarge = 0x0022;

constexpr uint16_t kQmiTlvResult = 0x02;
constexpr uint16_t kQmiTlvReportType = 0x10;
constexpr uint16_t kQmiTlvData = 0x01;
constexpr uint16_t kQmiTlvIndicationData = 0x02;
constexpr uint8_t kQmiSscReportTypeLarge = 0x01;

// SUID sensor and SSC protobuf message IDs.
constexpr uint64_t kSuidUidLow = 0xABABABABABABABABULL;
constexpr uint64_t kSuidUidHigh = 0xABABABABABABABABULL;

constexpr uint32_t kMsgRequestSuid = 512;
constexpr uint32_t kMsgResponseSuid = 768;
constexpr uint32_t kMsgRequestGetAttributes = 1;
constexpr uint32_t kMsgResponseGetAttributes = 128;
constexpr uint32_t kMsgRequestEnableReportContinuous = 513;
constexpr uint32_t kMsgRequestEnableReportOnChange = 514;
constexpr uint32_t kMsgResponseEnableReport = 768;
constexpr uint32_t kMsgRequestDisableReport = 10;
constexpr uint32_t kMsgReportMeasurementPickup = 1024;
constexpr uint32_t kMsgReportMeasurement = 1025;
constexpr uint32_t kMsgReportMeasurementProximity = 769;

// Sensor attribute IDs.
constexpr int32_t kAttrName = 0;
constexpr int32_t kAttrVendor = 1;
constexpr int32_t kAttrAvailable = 3;
constexpr int32_t kAttrSampleRate = 6;
constexpr int32_t kAttrStreamType = 16;
constexpr int32_t kAttrMountMatrix = 20;

constexpr uint64_t kStreamTypeContinuous = 0;
constexpr uint64_t kStreamTypeOnChange = 1;

struct SscUid {
    uint64_t low = 0;
    uint64_t high = 0;

    bool operator==(const SscUid& other) const {
        return low == other.low && high == other.high;
    }
    bool operator<(const SscUid& other) const {
        if (high != other.high) return high < other.high;
        return low < other.low;
    }
};

struct SscResponseBody {
    uint32_t msg_id = 0;
    uint64_t timestamp = 0;
    std::vector<uint8_t> payload;
};

struct SscClientResponse {
    SscUid uid;
    std::vector<SscResponseBody> responses;
};

struct SscSuidResponse {
    std::string data_type;
    std::vector<SscUid> uids;
};

struct SscAttr {
    int32_t id = 0;
    std::vector<std::string> strings;
    std::vector<float> floats;
    std::vector<uint64_t> integers;
    std::vector<bool> booleans;
};

struct SscAttrResponse {
    std::vector<SscAttr> attributes;
};

struct QmiPacket {
    uint8_t type = 0;
    uint16_t txn_id = 0;
    uint16_t msg_id = 0;
    const uint8_t* payload = nullptr;
    size_t payload_len = 0;
};

// Protobuf encoders.
std::vector<uint8_t> EncodeClientRequest(uint64_t uid_low, uint64_t uid_high, uint32_t msg_id,
                                         const std::vector<uint8_t>* payload);
std::vector<uint8_t> EncodeSuidRequest(const std::string& data_type, bool enable_updates,
                                       bool only_default_values);
std::vector<uint8_t> EncodeAttrRequest(bool enable_updates);
std::vector<uint8_t> EncodeEnableConfigRequest(float sample_rate);

// Protobuf decoders.
bool DecodeClientResponse(const uint8_t* data, size_t len, SscClientResponse* out);
bool DecodeSuidResponse(const uint8_t* data, size_t len, SscSuidResponse* out);
bool DecodeAttrResponse(const uint8_t* data, size_t len, SscAttrResponse* out);
bool DecodeFloatList(const uint8_t* data, size_t len, std::vector<float>* values,
                     int32_t* accuracy);
bool DecodeProximity(const uint8_t* data, size_t len, bool davinci, bool* near);

// QMI framing.
bool ParseQmiPacket(const uint8_t* data, size_t len, QmiPacket* out);
std::vector<uint8_t> BuildSscControlRequest(uint16_t txn_id, const std::vector<uint8_t>& payload);
bool ParseSscControlResponse(const QmiPacket& packet, uint16_t* result, uint16_t* error);
bool ExtractReportData(const QmiPacket& packet, const uint8_t** data, size_t* len);

}  // namespace nabu::ssc
