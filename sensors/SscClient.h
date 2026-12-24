/*
 * Minimal QRTR/QMI client for the Qualcomm Sensor Core (SSC) service.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "SscWire.h"

namespace nabu::ssc {

class SscClient {
  public:
    enum class ServiceEvent {
        kDown,
        kUp,
    };

    using ReportCallback = std::function<void(const SscUid& uid, uint32_t msg_id,
                                              const uint8_t* payload, size_t len)>;
    using ServiceEventCallback = std::function<void(ServiceEvent event)>;

    SscClient() = default;
    ~SscClient();

    SscClient(const SscClient&) = delete;
    SscClient& operator=(const SscClient&) = delete;

    bool Open();
    bool LookupService(int timeout_ms);
    void InvalidateService();
    void SetServiceEventCallback(ServiceEventCallback callback);
    bool QuerySuid(const std::string& data_type, int timeout_ms, std::vector<SscUid>* uids,
                   bool* responded);
    bool QueryAttributes(const SscUid& uid, int timeout_ms, SscAttrResponse* attrs);
    bool EnableContinuous(const SscUid& uid, float sample_rate);
    bool EnableOnChange(const SscUid& uid);
    bool Disable(const SscUid& uid);
    bool Start(ReportCallback callback);
    void Stop();

    bool service_ready() const { return fd_.load() >= 0 && service_port_.load() != 0; }
    uint32_t service_node() const { return service_node_.load(); }
    uint32_t service_port() const { return service_port_.load(); }

  private:
    bool LookupOnce(int timeout_ms);
    bool SendClientRequest(const SscUid& uid, uint32_t msg_id,
                           const std::vector<uint8_t>* payload);
    bool ReadQmiPacket(int timeout_ms, std::vector<uint8_t>* storage, QmiPacket* packet);
    bool WaitForResponse(const SscUid& uid, uint32_t response_msg_id, int timeout_ms,
                         SscClientResponse* out);
    void RxLoop();

    std::atomic<int> fd_{-1};
    uint32_t local_node_ = 1;
    std::atomic<uint32_t> service_node_{0};
    std::atomic<uint32_t> service_port_{0};
    uint16_t next_txn_id_ = 1;
    std::mutex tx_mutex_;
    std::mutex event_cb_mutex_;
    std::thread rx_thread_;
    std::atomic<bool> rx_running_{false};
    ReportCallback report_callback_;
    ServiceEventCallback service_event_callback_;
};

}  // namespace nabu::ssc
