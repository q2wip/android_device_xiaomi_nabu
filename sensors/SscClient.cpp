/*
 * Minimal QRTR/QMI client for the Qualcomm Sensor Core (SSC) service.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "NabuSsc"

#include "SscClient.h"

#include <android-base/logging.h>
#include <endian.h>
#include <linux/qrtr.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>

#ifndef AF_QIPCRTR
#define AF_QIPCRTR 42
#endif
#ifndef QRTR_NODE_BCAST
#define QRTR_NODE_BCAST 0xffffffffu
#define QRTR_PORT_CTRL 0xfffffffeu
#endif

namespace nabu::ssc {
namespace {

using Clock = std::chrono::steady_clock;

int RemainingMs(Clock::time_point deadline) {
    const auto now = Clock::now();
    if (now >= deadline) return 0;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
    if (ms > 0x7fffffff) return 0x7fffffff;
    return static_cast<int>(ms);
}

}  // namespace

SscClient::~SscClient() {
    Stop();
}

bool SscClient::Open() {
    std::lock_guard<std::mutex> lock(tx_mutex_);
    if (fd_.load() >= 0) return true;
    const int sock = socket(AF_QIPCRTR, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (sock < 0) {
        LOG(ERROR) << "socket(AF_QIPCRTR) failed: " << strerror(errno);
        return false;
    }

    struct sockaddr_qrtr local = {};
    socklen_t len = sizeof(local);
    if (getsockname(sock, reinterpret_cast<struct sockaddr*>(&local), &len) != 0 ||
        local.sq_family != AF_QIPCRTR) {
        LOG(ERROR) << "getsockname(AF_QIPCRTR) failed: " << strerror(errno);
        close(sock);
        return false;
    }
    local_node_ = local.sq_node != 0 ? local.sq_node : 1;
    fd_.store(sock);
    LOG(INFO) << "QRTR socket ready (local node " << local_node_ << ")";
    return true;
}

bool SscClient::LookupOnce(int timeout_ms) {
    struct qrtr_ctrl_pkt request = {};
    request.cmd = htole32(QRTR_TYPE_NEW_LOOKUP);
    request.server.service = htole32(kQmiServiceSsc);
    request.server.instance = 0;

    struct sockaddr_qrtr dst = {};
    dst.sq_family = AF_QIPCRTR;
    dst.sq_node = local_node_;
    dst.sq_port = QRTR_PORT_CTRL;
    const int fd = fd_.load();
    if (fd < 0) return false;
    const ssize_t sent = sendto(fd, &request, sizeof(request), 0,
                                reinterpret_cast<struct sockaddr*>(&dst), sizeof(dst));
    if (sent != static_cast<ssize_t>(sizeof(request))) {
        LOG(WARNING) << "QRTR lookup sendto failed: " << strerror(errno);
        return false;
    }

    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    uint8_t buf[512];
    while (RemainingMs(deadline) > 0) {
        struct pollfd pfd = {fd, POLLIN, 0};
        const int ret = poll(&pfd, 1, RemainingMs(deadline));
        if (ret < 0) {
            if (errno == EINTR) continue;
            LOG(WARNING) << "QRTR lookup poll failed: " << strerror(errno);
            return false;
        }
        if (ret == 0) break;

        struct sockaddr_qrtr from = {};
        socklen_t from_len = sizeof(from);
        const ssize_t n = recvfrom(fd, buf, sizeof(buf), 0,
                                   reinterpret_cast<struct sockaddr*>(&from), &from_len);
        if (n < 0) {
            if (errno == EINTR) continue;
            LOG(WARNING) << "QRTR lookup recvfrom failed: " << strerror(errno);
            return false;
        }
        if (from.sq_port != QRTR_PORT_CTRL || n < static_cast<ssize_t>(sizeof(qrtr_ctrl_pkt))) {
            continue;
        }
        const auto* pkt = reinterpret_cast<const struct qrtr_ctrl_pkt*>(buf);
        if (le32toh(pkt->cmd) != QRTR_TYPE_NEW_SERVER) continue;
        const uint32_t service = le32toh(pkt->server.service);
        const uint32_t node = le32toh(pkt->server.node);
        const uint32_t port = le32toh(pkt->server.port);
        if (service == kQmiServiceSsc && port != 0) {
            service_node_.store(node);
            service_port_.store(port);
            LOG(INFO) << "found SSC QRTR service " << service << " at node " << node
                      << " port " << port;
            return true;
        }
    }
    return false;
}

void SscClient::InvalidateService() {
    service_port_.store(0);
    service_node_.store(0);
}

void SscClient::SetServiceEventCallback(ServiceEventCallback callback) {
    std::lock_guard<std::mutex> lock(event_cb_mutex_);
    service_event_callback_ = std::move(callback);
}

bool SscClient::LookupService(int timeout_ms) {
    if (fd_.load() < 0 && !Open()) return false;
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (RemainingMs(deadline) > 0) {
        if (LookupOnce(std::min(500, RemainingMs(deadline)))) return true;
        if (RemainingMs(deadline) > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }
    return false;
}

bool SscClient::ReadQmiPacket(int timeout_ms, std::vector<uint8_t>* storage,
                              QmiPacket* packet) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    storage->resize(65536);
    while (true) {
        const int fd = fd_.load();
        if (fd < 0) return false;
        const int remaining = RemainingMs(deadline);
        if (remaining <= 0) return false;
        struct pollfd pfd = {fd, POLLIN, 0};
        const int ret = poll(&pfd, 1, remaining);
        if (ret < 0) {
            if (errno == EINTR) continue;
            LOG(WARNING) << "QRTR poll failed: " << strerror(errno);
            return false;
        }
        if (ret == 0) return false;

        struct sockaddr_qrtr from = {};
        socklen_t from_len = sizeof(from);
        const ssize_t n = recvfrom(fd, storage->data(), storage->size(), 0,
                                   reinterpret_cast<struct sockaddr*>(&from), &from_len);
        if (n < 0) {
            if (errno == EINTR) continue;
            LOG(WARNING) << "QRTR recvfrom failed: " << strerror(errno);
            return false;
        }
        if (from.sq_port == QRTR_PORT_CTRL && n >= static_cast<ssize_t>(sizeof(qrtr_ctrl_pkt))) {
            const auto* pkt = reinterpret_cast<const struct qrtr_ctrl_pkt*>(storage->data());
            const uint32_t cmd = le32toh(pkt->cmd);
            const uint32_t service = le32toh(pkt->server.service);
            const uint32_t node = le32toh(pkt->server.node);
            const uint32_t port = le32toh(pkt->server.port);
            if (service == kQmiServiceSsc) {
                ServiceEventCallback cb;
                {
                    std::lock_guard<std::mutex> lock(event_cb_mutex_);
                    cb = service_event_callback_;
                }
                if (cmd == QRTR_TYPE_DEL_SERVER &&
                    node == service_node_.load() && port == service_port_.load()) {
                    LOG(WARNING) << "SSC QRTR service disappeared (node " << node
                                 << " port " << port << ")";
                    InvalidateService();
                    if (cb) cb(ServiceEvent::kDown);
                } else if (cmd == QRTR_TYPE_NEW_SERVER && port != 0 &&
                           (node != service_node_.load() || port != service_port_.load())) {
                    LOG(INFO) << "SSC QRTR service appeared (node " << node
                              << " port " << port << ")";
                    service_node_.store(node);
                    service_port_.store(port);
                    if (cb) cb(ServiceEvent::kUp);
                }
            }
            continue;
        }
        const uint32_t cur_port = service_port_.load();
        const uint32_t cur_node = service_node_.load();
        if (cur_port == 0 || from.sq_port != cur_port || from.sq_node != cur_node) {
            continue;  // Unrelated node or service currently down
        }
        storage->resize(static_cast<size_t>(n));
        if (!ParseQmiPacket(storage->data(), storage->size(), packet)) {
            LOG(WARNING) << "invalid QMI packet (" << n << " bytes)";
            continue;
        }
        return true;
    }
}

bool SscClient::SendClientRequest(const SscUid& uid, uint32_t msg_id,
                                  const std::vector<uint8_t>* payload) {
    const uint32_t port = service_port_.load();
    const uint32_t node = service_node_.load();
    if (port == 0) return false;
    const std::vector<uint8_t> pb = EncodeClientRequest(uid.low, uid.high, msg_id, payload);
    if (pb.empty()) return false;

    std::lock_guard<std::mutex> lock(tx_mutex_);
    const int fd = fd_.load();
    if (fd < 0) return false;
    const uint16_t txn = next_txn_id_++;
    if (next_txn_id_ == 0) next_txn_id_ = 1;
    const std::vector<uint8_t> qmi = BuildSscControlRequest(txn, pb);
    if (qmi.empty()) return false;

    struct sockaddr_qrtr dst = {};
    dst.sq_family = AF_QIPCRTR;
    dst.sq_node = node;
    dst.sq_port = port;
    const ssize_t sent = sendto(fd, qmi.data(), qmi.size(), 0,
                                reinterpret_cast<struct sockaddr*>(&dst), sizeof(dst));
    if (sent != static_cast<ssize_t>(qmi.size())) {
        LOG(WARNING) << "SSC request sendto failed (msg_id " << msg_id
                     << "): " << strerror(errno);
        return false;
    }
    return true;
}

bool SscClient::WaitForResponse(const SscUid& uid, uint32_t response_msg_id, int timeout_ms,
                                SscClientResponse* out) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    std::vector<uint8_t> storage;
    while (RemainingMs(deadline) > 0) {
        QmiPacket packet;
        if (!ReadQmiPacket(std::min(200, RemainingMs(deadline)), &storage, &packet)) continue;

        if (packet.type == kQmiTypeResponse && packet.msg_id == kQmiMsgSscControl) {
            uint16_t result = 0;
            uint16_t error = 0;
            if (ParseSscControlResponse(packet, &result, &error)) {
                if (result != 0) {
                    LOG(WARNING) << "SSC QMI control error result=" << result
                                 << " error=" << error;
                }
            }
            continue;
        }
        if (packet.type != kQmiTypeIndication) continue;

        const uint8_t* data = nullptr;
        size_t len = 0;
        if (!ExtractReportData(packet, &data, &len)) continue;
        SscClientResponse response;
        if (!DecodeClientResponse(data, len, &response)) {
            LOG(WARNING) << "failed to decode SSC client response";
            continue;
        }
        if (!(response.uid == uid)) continue;
        for (const auto& body : response.responses) {
            if (body.msg_id == response_msg_id) {
                *out = std::move(response);
                return true;
            }
        }
    }
    return false;
}

bool SscClient::QuerySuid(const std::string& data_type, int timeout_ms,
                          std::vector<SscUid>* uids, bool* responded) {
    uids->clear();
    *responded = false;
    const SscUid suid = {kSuidUidLow, kSuidUidHigh};
    const std::vector<uint8_t> request = EncodeSuidRequest(data_type, false, true);
    if (!SendClientRequest(suid, kMsgRequestSuid, &request)) return false;

    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (RemainingMs(deadline) > 0) {
        SscClientResponse response;
        if (!WaitForResponse(suid, kMsgResponseSuid, RemainingMs(deadline), &response)) break;
        for (const auto& body : response.responses) {
            if (body.msg_id != kMsgResponseSuid) continue;
            SscSuidResponse suid_response;
            if (!DecodeSuidResponse(body.payload.data(), body.payload.size(), &suid_response)) {
                continue;
            }
            if (suid_response.data_type != data_type) continue;
            *uids = std::move(suid_response.uids);
            *responded = true;
            return true;
        }
    }
    return false;
}

bool SscClient::QueryAttributes(const SscUid& uid, int timeout_ms, SscAttrResponse* attrs) {
    const std::vector<uint8_t> request = EncodeAttrRequest(false);
    if (!SendClientRequest(uid, kMsgRequestGetAttributes, &request)) return false;
    SscClientResponse response;
    if (!WaitForResponse(uid, kMsgResponseGetAttributes, timeout_ms, &response)) return false;
    for (const auto& body : response.responses) {
        if (body.msg_id != kMsgResponseGetAttributes) continue;
        if (DecodeAttrResponse(body.payload.data(), body.payload.size(), attrs)) return true;
    }
    return false;
}

bool SscClient::EnableContinuous(const SscUid& uid, float sample_rate) {
    const std::vector<uint8_t> payload = EncodeEnableConfigRequest(sample_rate);
    return SendClientRequest(uid, kMsgRequestEnableReportContinuous, &payload);
}

bool SscClient::EnableOnChange(const SscUid& uid) {
    return SendClientRequest(uid, kMsgRequestEnableReportOnChange, nullptr);
}

bool SscClient::Disable(const SscUid& uid) {
    return SendClientRequest(uid, kMsgRequestDisableReport, nullptr);
}

bool SscClient::Start(ReportCallback callback) {
    report_callback_ = std::move(callback);
    if (rx_running_.load()) return true;
    if (fd_.load() < 0) return false;
    rx_running_.store(true);
    rx_thread_ = std::thread(&SscClient::RxLoop, this);
    return true;
}

void SscClient::Stop() {
    rx_running_.store(false);
    if (rx_thread_.joinable()) rx_thread_.join();
    std::lock_guard<std::mutex> lock(tx_mutex_);
    const int fd = fd_.exchange(-1);
    if (fd >= 0) {
        close(fd);
    }
    InvalidateService();
}

void SscClient::RxLoop() {
    std::vector<uint8_t> storage;
    while (rx_running_.load()) {
        QmiPacket packet;
        if (!ReadQmiPacket(200, &storage, &packet)) continue;

        if (packet.type == kQmiTypeResponse && packet.msg_id == kQmiMsgSscControl) {
            uint16_t result = 0;
            uint16_t error = 0;
            if (ParseSscControlResponse(packet, &result, &error) && result != 0) {
                LOG(WARNING) << "SSC QMI control error result=" << result
                             << " error=" << error;
            }
            continue;
        }
        if (packet.type != kQmiTypeIndication) continue;

        const uint8_t* data = nullptr;
        size_t len = 0;
        if (!ExtractReportData(packet, &data, &len)) continue;
        SscClientResponse response;
        if (!DecodeClientResponse(data, len, &response)) {
            LOG(WARNING) << "failed to decode SSC indication";
            continue;
        }
        if (!report_callback_) continue;
        for (const auto& body : response.responses) {
            report_callback_(response.uid, body.msg_id, body.payload.data(), body.payload.size());
        }
    }
}

}  // namespace nabu::ssc
