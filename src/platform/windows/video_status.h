#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <list>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace VDISPLAY {
  struct encoder_window_t {
    double latency_p95_ms;
    double fps;
    std::size_t samples;
    std::chrono::steady_clock::time_point end;
  };

  // Owned by one encoder thread. Delayed output must be matched to its
  // original submission, not to the frame currently being submitted.
  class encoder_meter_t {
    using clock = std::chrono::steady_clock;
    struct input_t {
      std::int64_t id;
      clock::time_point start;
      bool completed;
    };

    std::array<input_t, 128> inputs {};
    std::array<double, 1024> latencies {};
    std::optional<clock::time_point> start;
    std::size_t outputs = 0;

  public:
    std::optional<encoder_window_t> ready;

    void submit(std::int64_t id, clock::time_point now = clock::now()) {
      inputs[id % inputs.size()] = {id, now, false};
    }

    void complete(std::int64_t id, clock::time_point now = clock::now()) {
      auto &input = inputs[id % inputs.size()];
      if (id <= 0 || input.id != id || now < input.start) {
        // A missing PTS or overwritten entry would make the rate unreliable.
        start.reset();
        outputs = 0;
        return;
      }
      if (input.completed) {
        return;
      }
      input.completed = true;
      if (!start) {
        start = now;
        return;
      }

      latencies[outputs++ % latencies.size()] = std::chrono::duration<double, std::milli>(now - input.start).count();
      const auto elapsed = now - *start;
      if (elapsed < std::chrono::seconds(1) || outputs < 2) {
        return;
      }
      const auto count = std::min(outputs, latencies.size());
      auto p95 = latencies.begin() + (95 * count - 1) / 100;
      std::nth_element(latencies.begin(), p95, latencies.begin() + count);
      ready = encoder_window_t {*p95, outputs / std::chrono::duration<double>(elapsed).count(), count, now};
      start = now;
      outputs = 0;
    }
  };

  struct stream_info_t {
    std::string gpu, display, encoder, codec;
    std::optional<encoder_window_t> window = std::nullopt;
  };

  struct video_status_t {
    std::string driver, render_gpu, virtual_display;
    std::string probe_encoder, diagnostic;
    stream_info_t stream;
  };

  // The Web UI must never inspect DXGI, touch the driver or read mutable
  // session objects from an HTTP thread. Publish at most one window per second.
  class video_status_store_t {
  public:
    void update(auto change) {
      std::lock_guard lock {mutex};
      change(status);
    }

    auto begin_stream(stream_info_t info) {
      std::lock_guard lock {mutex};
      return streams.insert(streams.end(), std::move(info));
    }

    void publish(std::list<stream_info_t>::iterator stream, const encoder_window_t &window) {
      std::lock_guard lock {mutex};
      stream->window = window;
    }

    void end_stream(std::list<stream_info_t>::iterator stream) {
      std::lock_guard lock {mutex};
      streams.erase(stream);
    }

    video_status_t read(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) {
      std::lock_guard lock {mutex};
      auto result = status;
      if (!streams.empty()) {
        result.stream = streams.back();
        if (result.stream.window && now - result.stream.window->end > std::chrono::seconds(2)) {
          result.stream.window.reset();
        }
        if (result.diagnostic.empty() && !result.virtual_display.empty() && result.stream.display == result.virtual_display &&
            !result.render_gpu.empty() && result.stream.gpu != result.render_gpu) {
          result.diagnostic = "gpu_mismatch";
        }
      }
      return result;
    }

  private:
    std::mutex mutex;
    video_status_t status;
    std::list<stream_info_t> streams;
  };

  inline video_status_store_t video_status;
}  // namespace VDISPLAY
