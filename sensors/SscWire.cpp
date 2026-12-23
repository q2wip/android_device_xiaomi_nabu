/*
 * Minimal Qualcomm Sensor Core (SSC) wire protocol helpers for nabu.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "SscWire.h"

#include <cstring>

namespace nabu::ssc {
namespace {

uint16_t ReadLe16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t ReadLe64(const uint8_t* p) {
    return static_cast<uint64_t>(ReadLe32(p)) | (static_cast<uint64_t>(ReadLe32(p + 4)) << 32);
}

void AppendLe16(std::vector<uint8_t>* out, uint16_t v) {
    out->push_back(static_cast<uint8_t>(v & 0xff));
    out->push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}

void AppendLe32(std::vector<uint8_t>* out, uint32_t v) {
    out->push_back(static_cast<uint8_t>(v & 0xff));
    out->push_back(static_cast<uint8_t>((v >> 8) & 0xff));
    out->push_back(static_cast<uint8_t>((v >> 16) & 0xff));
    out->push_back(static_cast<uint8_t>((v >> 24) & 0xff));
}

void AppendLe64(std::vector<uint8_t>* out, uint64_t v) {
    AppendLe32(out, static_cast<uint32_t>(v & 0xffffffffULL));
    AppendLe32(out, static_cast<uint32_t>(v >> 32));
}

float BitsToFloat(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

uint32_t FloatToBits(float f) {
    uint32_t bits;
    std::memcpy(&bits, &f, sizeof(bits));
    return bits;
}

class Writer {
  public:
    void Varint(uint64_t v) {
        while (v >= 0x80) {
            buf_.push_back(static_cast<uint8_t>((v & 0x7f) | 0x80));
            v >>= 7;
        }
        buf_.push_back(static_cast<uint8_t>(v));
    }

    void Tag(uint32_t field, uint32_t wire) { Varint((static_cast<uint64_t>(field) << 3) | wire); }

    void Int32(uint32_t field, int32_t v) {
        Tag(field, 0);
        Varint(static_cast<uint64_t>(static_cast<int64_t>(v)));
    }

    void Bool(uint32_t field, bool v) {
        Tag(field, 0);
        Varint(v ? 1 : 0);
    }

    void Fixed32(uint32_t field, uint32_t v) {
        Tag(field, 5);
        AppendLe32(&buf_, v);
    }

    void Float(uint32_t field, float v) { Fixed32(field, FloatToBits(v)); }

    void Fixed64(uint32_t field, uint64_t v) {
        Tag(field, 1);
        AppendLe64(&buf_, v);
    }

    void Bytes(uint32_t field, const uint8_t* data, size_t len) {
        Tag(field, 2);
        Varint(len);
        if (len != 0) {
            buf_.insert(buf_.end(), data, data + len);
        }
    }

    void String(uint32_t field, const std::string& s) {
        Bytes(field, reinterpret_cast<const uint8_t*>(s.data()), s.size());
    }

    void Message(uint32_t field, const std::vector<uint8_t>& msg) {
        Bytes(field, msg.data(), msg.size());
    }

    std::vector<uint8_t> Take() { return std::move(buf_); }

  private:
    std::vector<uint8_t> buf_;
};

class Reader {
  public:
    Reader(const uint8_t* data, size_t len) : p_(data), end_(data + len) {}

    bool ok() const { return ok_; }
    bool done() const { return !ok_ || p_ >= end_; }

    bool ReadTag(uint32_t* field, uint32_t* wire) {
        uint64_t key = 0;
        if (!ReadVarint(&key)) return false;
        *field = static_cast<uint32_t>(key >> 3);
        *wire = static_cast<uint32_t>(key & 0x7);
        if (*field == 0) {
            ok_ = false;
            return false;
        }
        return true;
    }

    bool ReadVarint(uint64_t* out) {
        uint64_t value = 0;
        for (unsigned int i = 0; i < 10; i++) {
            if (p_ >= end_) {
                ok_ = false;
                return false;
            }
            const uint8_t byte = *p_++;
            if (i == 9 && (byte & 0xfe) != 0) {
                ok_ = false;
                return false;
            }
            value |= static_cast<uint64_t>(byte & 0x7f) << (7 * i);
            if ((byte & 0x80) == 0) {
                *out = value;
                return true;
            }
        }
        ok_ = false;
        return false;
    }

    bool ReadFixed32(uint32_t* out) {
        if (end_ - p_ < 4) {
            ok_ = false;
            return false;
        }
        *out = ReadLe32(p_);
        p_ += 4;
        return true;
    }

    bool ReadFixed64(uint64_t* out) {
        if (end_ - p_ < 8) {
            ok_ = false;
            return false;
        }
        *out = ReadLe64(p_);
        p_ += 8;
        return true;
    }

    bool ReadBytes(const uint8_t** data, size_t* len) {
        uint64_t n = 0;
        if (!ReadVarint(&n)) return false;
        if (n > static_cast<uint64_t>(end_ - p_)) {
            ok_ = false;
            return false;
        }
        *data = p_;
        *len = static_cast<size_t>(n);
        p_ += n;
        return true;
    }

    bool SkipField(uint32_t wire) {
        switch (wire) {
            case 0: {
                uint64_t ignored = 0;
                return ReadVarint(&ignored);
            }
            case 1: {
                uint64_t ignored = 0;
                return ReadFixed64(&ignored);
            }
            case 2: {
                const uint8_t* ignored = nullptr;
                size_t len = 0;
                return ReadBytes(&ignored, &len);
            }
            case 5: {
                uint32_t ignored = 0;
                return ReadFixed32(&ignored);
            }
            default:
                ok_ = false;
                return false;
        }
    }

  private:
    const uint8_t* p_;
    const uint8_t* end_;
    bool ok_ = true;
};

bool ParseUid(const uint8_t* data, size_t len, SscUid* uid) {
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 1) {
            if (!r.ReadFixed64(&uid->low)) return false;
        } else if (field == 2 && wire == 1) {
            if (!r.ReadFixed64(&uid->high)) return false;
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

bool ParseClientResponseBody(const uint8_t* data, size_t len, SscResponseBody* body) {
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 5) {
            uint32_t value = 0;
            if (!r.ReadFixed32(&value)) return false;
            body->msg_id = value;
        } else if (field == 2 && wire == 1) {
            if (!r.ReadFixed64(&body->timestamp)) return false;
        } else if (field == 3 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            body->payload.assign(p, p + n);
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

bool ParseAttrValue(const uint8_t* data, size_t len, SscAttr* attr) {
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 2 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            attr->strings.emplace_back(reinterpret_cast<const char*>(p), n);
        } else if (field == 3 && wire == 5) {
            uint32_t bits = 0;
            if (!r.ReadFixed32(&bits)) return false;
            attr->floats.push_back(BitsToFloat(bits));
        } else if (field == 4 && wire == 1) {
            uint64_t value = 0;
            if (!r.ReadFixed64(&value)) return false;
            attr->integers.push_back(value);
        } else if (field == 5 && wire == 0) {
            uint64_t value = 0;
            if (!r.ReadVarint(&value)) return false;
            attr->booleans.push_back(value != 0);
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

bool ParseAttrArrayValue(const uint8_t* data, size_t len, SscAttr* attr) {
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            if (!ParseAttrValue(p, n, attr)) return false;
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

bool ParseAttr(const uint8_t* data, size_t len, SscAttr* attr) {
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 0) {
            uint64_t value = 0;
            if (!r.ReadVarint(&value)) return false;
            attr->id = static_cast<int32_t>(value);
        } else if (field == 2 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            if (!ParseAttrArrayValue(p, n, attr)) return false;
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

void AppendTlv(std::vector<uint8_t>* out, uint8_t type, const std::vector<uint8_t>& value) {
    out->push_back(type);
    AppendLe16(out, static_cast<uint16_t>(value.size()));
    out->insert(out->end(), value.begin(), value.end());
}

}  // namespace

std::vector<uint8_t> EncodeClientRequest(uint64_t uid_low, uint64_t uid_high, uint32_t msg_id,
                                         const std::vector<uint8_t>* payload) {
    Writer uid;
    uid.Fixed64(1, uid_low);
    uid.Fixed64(2, uid_high);

    Writer config;
    config.Int32(1, 1);  // SSC_PROCESSOR_APSS
    config.Int32(2, 0);  // SSC_SUSPEND_MODE_WAKEUP

    Writer request;
    if (payload != nullptr) {
        request.Bytes(2, payload->data(), payload->size());
    }

    Writer out;
    out.Message(1, uid.Take());
    out.Fixed32(2, msg_id);
    out.Message(3, config.Take());
    out.Message(4, request.Take());
    return out.Take();
}

std::vector<uint8_t> EncodeSuidRequest(const std::string& data_type, bool enable_updates,
                                       bool only_default_values) {
    Writer out;
    out.String(1, data_type);
    out.Bool(2, enable_updates);
    out.Bool(3, only_default_values);
    return out.Take();
}

std::vector<uint8_t> EncodeAttrRequest(bool enable_updates) {
    Writer out;
    out.Bool(2, enable_updates);
    return out.Take();
}

std::vector<uint8_t> EncodeEnableConfigRequest(float sample_rate) {
    Writer out;
    out.Float(1, sample_rate);
    return out.Take();
}

bool DecodeClientResponse(const uint8_t* data, size_t len, SscClientResponse* out) {
    *out = SscClientResponse();
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            if (!ParseUid(p, n, &out->uid)) return false;
        } else if (field == 2 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            SscResponseBody body;
            if (!ParseClientResponseBody(p, n, &body)) return false;
            out->responses.push_back(std::move(body));
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

bool DecodeSuidResponse(const uint8_t* data, size_t len, SscSuidResponse* out) {
    *out = SscSuidResponse();
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            out->data_type.assign(reinterpret_cast<const char*>(p), n);
        } else if (field == 2 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            SscUid uid;
            if (!ParseUid(p, n, &uid)) return false;
            out->uids.push_back(uid);
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

bool DecodeAttrResponse(const uint8_t* data, size_t len, SscAttrResponse* out) {
    *out = SscAttrResponse();
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            SscAttr attr;
            if (!ParseAttr(p, n, &attr)) return false;
            out->attributes.push_back(std::move(attr));
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

bool DecodeFloatList(const uint8_t* data, size_t len, std::vector<float>* values,
                     int32_t* accuracy) {
    values->clear();
    *accuracy = 0;
    Reader r(data, len);
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 5) {
            uint32_t bits = 0;
            if (!r.ReadFixed32(&bits)) return false;
            values->push_back(BitsToFloat(bits));
        } else if (field == 1 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            if (n % 4 != 0) return false;
            for (size_t i = 0; i < n; i += 4) {
                values->push_back(BitsToFloat(ReadLe32(p + i)));
            }
        } else if (field == 2 && wire == 0) {
            uint64_t value = 0;
            if (!r.ReadVarint(&value)) return false;
            *accuracy = static_cast<int32_t>(value);
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    return r.ok();
}

bool DecodeProximity(const uint8_t* data, size_t len, bool davinci, bool* near) {
    *near = false;
    Reader r(data, len);
    if (!davinci) {
        int32_t near_value = 0;
        while (!r.done()) {
            uint32_t field = 0;
            uint32_t wire = 0;
            if (!r.ReadTag(&field, &wire)) return false;
            if (field == 1 && wire == 0) {
                uint64_t value = 0;
                if (!r.ReadVarint(&value)) return false;
                near_value = static_cast<int32_t>(value);
            } else if (!r.SkipField(wire)) {
                return false;
            }
        }
        if (!r.ok()) return false;
        *near = near_value == 1;
        return true;
    }

    std::vector<uint8_t> blob;
    while (!r.done()) {
        uint32_t field = 0;
        uint32_t wire = 0;
        if (!r.ReadTag(&field, &wire)) return false;
        if (field == 1 && wire == 2) {
            const uint8_t* p = nullptr;
            size_t n = 0;
            if (!r.ReadBytes(&p, &n)) return false;
            if (blob.empty() && n != 0) blob.assign(p, p + n);
        } else if (!r.SkipField(wire)) {
            return false;
        }
    }
    if (!r.ok()) return false;
    if (blob.size() < sizeof(float)) return false;
    *near = BitsToFloat(ReadLe32(blob.data())) != 0.0f;
    return true;
}

bool ParseQmiPacket(const uint8_t* data, size_t len, QmiPacket* out) {
    if (len < 7) return false;
    const uint16_t msg_len = ReadLe16(data + 5);
    if (msg_len > len - 7) return false;
    out->type = data[0];
    out->txn_id = ReadLe16(data + 1);
    out->msg_id = ReadLe16(data + 3);
    out->payload = data + 7;
    out->payload_len = msg_len;
    return true;
}

std::vector<uint8_t> BuildSscControlRequest(uint16_t txn_id,
                                            const std::vector<uint8_t>& payload) {
    if (payload.size() > 0xffff - 2) return {};
    std::vector<uint8_t> tlvs;
    AppendTlv(&tlvs, static_cast<uint8_t>(kQmiTlvReportType), {kQmiSscReportTypeLarge});

    std::vector<uint8_t> data;
    AppendLe16(&data, static_cast<uint16_t>(payload.size()));
    data.insert(data.end(), payload.begin(), payload.end());
    AppendTlv(&tlvs, static_cast<uint8_t>(kQmiTlvData), data);

    if (tlvs.size() > 0xffff) return {};
    std::vector<uint8_t> out;
    out.reserve(7 + tlvs.size());
    out.push_back(kQmiTypeRequest);
    AppendLe16(&out, txn_id);
    AppendLe16(&out, kQmiMsgSscControl);
    AppendLe16(&out, static_cast<uint16_t>(tlvs.size()));
    out.insert(out.end(), tlvs.begin(), tlvs.end());
    return out;
}

bool ParseSscControlResponse(const QmiPacket& packet, uint16_t* result, uint16_t* error) {
    *result = 0;
    *error = 0;
    if (packet.type != kQmiTypeResponse || packet.msg_id != kQmiMsgSscControl) return false;
    bool found = false;
    const uint8_t* p = packet.payload;
    const uint8_t* end = packet.payload + packet.payload_len;
    while (end - p >= 3) {
        const uint8_t type = p[0];
        const uint16_t len = ReadLe16(p + 1);
        p += 3;
        if (len > static_cast<size_t>(end - p)) return false;
        if (type == kQmiTlvResult && len >= 2) {
            *result = ReadLe16(p);
            if (len >= 4) *error = ReadLe16(p + 2);
            found = true;
            break;
        }
        p += len;
    }
    return found;
}

bool ExtractReportData(const QmiPacket& packet, const uint8_t** data, size_t* len) {
    *data = nullptr;
    *len = 0;
    if (packet.type != kQmiTypeIndication) return false;
    if (packet.msg_id != kQmiMsgSscReportLarge && packet.msg_id != kQmiMsgSscReportSmall) {
        return false;
    }
    const uint8_t* p = packet.payload;
    const uint8_t* end = packet.payload + packet.payload_len;
    while (end - p >= 3) {
        const uint8_t type = p[0];
        const uint16_t tlv_len = ReadLe16(p + 1);
        p += 3;
        if (tlv_len > static_cast<size_t>(end - p)) return false;
        if (type == kQmiTlvIndicationData && tlv_len >= 2) {
            const uint16_t payload_len = ReadLe16(p);
            if (payload_len > tlv_len - 2) return false;
            *data = p + 2;
            *len = payload_len;
            return true;
        }
        p += tlv_len;
    }
    return false;
}

}  // namespace nabu::ssc
