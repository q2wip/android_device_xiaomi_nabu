/*
 * Retry state for SSC sensor-kind discovery.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <cstddef>
#include <vector>

namespace nabu::sensors {

// Tracks per-kind confirmation state so an early SLPI boot that answers empty
// SUID responses does not permanently resolve every sensor as unavailable.
// Empty responses are ignored while no sensor has been found yet. Once at
// least one sensor exists, a kind is marked unavailable only after
// `empty_confirm_passes` consecutive empty responses.
class DiscoveryRetryPolicy {
  public:
    DiscoveryRetryPolicy(size_t kind_count, int empty_confirm_passes)
          : empty_hits_(kind_count, 0),
            resolved_(kind_count, false),
            empty_confirm_passes_(empty_confirm_passes > 0 ? empty_confirm_passes : 1) {}

    bool resolved(size_t index) const {
        return index < resolved_.size() && resolved_[index];
    }

    size_t unresolved() const {
        size_t count = 0;
        for (bool done : resolved_) {
            if (!done) ++count;
        }
        return count;
    }

    void MarkResolved(size_t index) {
        if (index < resolved_.size()) resolved_[index] = true;
    }

    void OnPresenceResponse(size_t index) {
        if (index < empty_hits_.size()) empty_hits_[index] = 0;
    }

    // Returns true when this empty response resolves the kind as unavailable.
    bool OnEmptyResponse(size_t index, bool any_sensor_found) {
        if (index >= resolved_.size() || resolved_[index] || !any_sensor_found) return false;
        if (++empty_hits_[index] < empty_confirm_passes_) return false;
        resolved_[index] = true;
        return true;
    }

  private:
    std::vector<int> empty_hits_;
    std::vector<bool> resolved_;
    int empty_confirm_passes_;
};

}  // namespace nabu::sensors
