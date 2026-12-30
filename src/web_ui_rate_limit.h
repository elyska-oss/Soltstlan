/**
 * @file src/web_ui_rate_limit.h
 * @brief Login backoff for the single Web UI administrator and its socket peers.
 */
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <string>
#include <unordered_map>

namespace confighttp {
  // Owned by the same single-threaded Web UI server as the administrator session.
  class login_rate_limiter_t {
    using clock = std::chrono::steady_clock;
    using seconds = std::chrono::seconds;

    static constexpr std::size_t threshold = 5;
    static constexpr std::size_t max_peers = 256;
    static constexpr std::array backoff {seconds {30}, seconds {60}, seconds {120}, seconds {300}};

    struct counter_t {
      std::size_t failures = 0;
      clock::time_point last_failure {};

      void record(clock::time_point now) {
        if (failures < threshold + backoff.size() - 1) {
          ++failures;
        }
        last_failure = now;
      }

      seconds retry_after(clock::time_point now) const {
        if (failures < threshold) {
          return seconds::zero();
        }
        const auto remaining = backoff[failures - threshold] - (now - last_failure);
        return std::max(seconds::zero(), std::chrono::ceil<seconds>(remaining));
      }
    };

    counter_t global;
    std::unordered_map<std::string, counter_t> peers;

  public:
    seconds retry_after(const std::string &peer, clock::time_point now = clock::now()) const {
      const auto it = peers.find(peer);
      const auto local = it == peers.end() ? seconds::zero() : it->second.retry_after(now);
      return std::max(local, global.retry_after(now));
    }

    seconds record_failure(const std::string &peer, clock::time_point now = clock::now()) {
      // Rejected retries cannot prolong an existing lockout or fill the map.
      if (const auto wait = retry_after(peer, now); wait > seconds::zero()) {
        return wait;
      }
      if (peers.size() >= max_peers && !peers.contains(peer)) {
        const auto oldest = std::ranges::min_element(peers, {}, [](const auto &entry) {
          return entry.second.last_failure;
        });
        peers.erase(oldest);
      }
      peers[peer].record(now);
      global.record(now);
      return retry_after(peer, now);
    }

    void reset() {
      global = {};
      peers.clear();
    }

    std::size_t tracked_peers() const {
      return peers.size();
    }
  };
}  // namespace confighttp
