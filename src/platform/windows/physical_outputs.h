/**
 * @file src/platform/windows/physical_outputs.h
 * @brief Single-output Windows desktop controls. The caller serializes changes.
 */
#pragma once

#include <climits>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace physical_outputs {
  struct Mode {
    unsigned width {};
    unsigned height {};
    unsigned millihertz {};

    bool operator==(const Mode &) const = default;
  };

  struct Device {
    std::string id {};
    std::string name {};
    std::string connector {};
    std::string display {};  // Only a currently attached, verified GDI/DXGI output.
    bool active {};
    bool primary {};
    Mode mode {};  // Desktop pixels and target refresh.
    std::optional<bool> hdr {};
    std::vector<Mode> modes {};  // Inactive targets can report only a preferred mode.
    Mode signal {};  // Target signal pixels can differ with GPU scaling.
    std::string monitor_path {};  // Transient identity for idle polling only.
    bool restorable {true};  // Our saved TV mode is progressive and unrotated.
  };

  [[nodiscard]] std::vector<Device> enumerate();
  [[nodiscard]] bool apply(const std::string &id, const Mode &mode, std::optional<bool> hdr);
  [[nodiscard]] bool verified(const std::string &id, const std::string &display);
  [[nodiscard]] bool unchanged_local_output(const Device &tv);
  [[nodiscard]] bool identify();

  namespace detail {
    // The desktop refresh selected in Windows can differ from the wire
    // timing. Only fall back to the latter for a missing or placeholder rate.
    constexpr bool use_signal_refresh(unsigned path_mhz, unsigned signal_mhz) {
      return path_mhz <= 1000 && signal_mhz > path_mhz;
    }

    constexpr unsigned millihertz(unsigned numerator, unsigned denominator) {
      if (!denominator) {
        return 0;
      }
      const auto rounded = (std::uint64_t {numerator} * 1000 + denominator / 2) / denominator;
      return rounded > UINT_MAX ? 0 : static_cast<unsigned>(rounded);
    }

    // Reconstruct e.g. 60000/1001 from 59940 mHz without folding it into 60 Hz.
    struct Rate {
      unsigned numerator {};
      unsigned denominator {};
    };

    constexpr Rate rate(unsigned mhz) {
      const auto hz = (std::uint64_t {mhz} * 1001 + 500000) / 1000000;
      if (hz && hz * 1000 <= UINT_MAX && millihertz(hz * 1000, 1001) == mhz) {
        return {static_cast<unsigned>(hz * 1000), 1001};
      }
      return mhz % 1000 == 0 ? Rate {mhz / 1000, 1} : Rate {mhz, 1000};
    }

    constexpr Mode resolve(Mode requested, Mode baseline) {
      return {
        requested.width ? requested.width : baseline.width,
        requested.height ? requested.height : baseline.height,
        requested.millihertz ? requested.millihertz : baseline.millihertz
      };
    }

    // Integer client frame rates can describe their NTSC counterparts. A
    // fractional request is explicit and must not be rounded up to an integer.
    constexpr unsigned ntsc_rate(unsigned mhz) {
      switch (mhz) {
        case 24000:
        case 30000:
        case 60000:
        case 120000:
        case 240000:
          return millihertz(mhz, 1001);
        default:
          return 0;
      }
    }

    constexpr bool matches(Mode requested, Mode actual) {
      return actual.width && actual.height && actual.millihertz && requested.width == actual.width &&
             requested.height == actual.height &&
             (requested.millihertz == actual.millihertz || ntsc_rate(requested.millihertz) == actual.millihertz);
    }
  }  // namespace detail
}  // namespace physical_outputs
