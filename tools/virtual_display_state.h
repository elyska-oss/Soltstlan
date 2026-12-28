/**
 * @file tools/virtual_display_state.h
 * @brief Device ownership and package cleanup policy for the Windows helper.
 */
#pragma once

#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vda {
  constexpr wchar_t instance[] = L"ROOT\\SOLTSTLANVDA\\0000";
  constexpr wchar_t hardware[] = L"Root\\Soltstlan\\SoltstlanVDA";

  // Newest first. Keep the SHA-256 of each previously managed release here
  // so upgrades can rebind or roll back without trusting arbitrary receipts.
  struct release {
    const wchar_t *version;
    const wchar_t *digest;
  };

  constexpr release releases[] {
    {L"0.1.0.2", L"1f9e59eb7169a238c11998dc144d8fd7ad270e1575d4154510e17c13df6c5cb4"}
  };
  constexpr auto expected_inf = releases[0].digest;

  inline std::wstring_view version_for(std::wstring_view digest) {
    for (const auto &entry : releases) {
      if (entry.digest == digest) {
        return entry.version;
      }
    }
    return {};
  }

  inline bool oem_name(std::wstring_view name) {
    return name.starts_with(L"oem") && name.ends_with(L".inf") &&
           name.size() >= 8 && name.size() <= 17 && name.find_first_not_of(L"0123456789", 3) == name.size() - 4;
  }

  struct package {
    std::wstring digest;
    bool owned;
  };

  // A single registry value makes a staged upgrade recoverable. Keep the
  // previous package until the new binding has a working device interface.
  using receipt = std::map<std::wstring, package>;

  inline std::wstring serialize(const receipt &packages) {
    std::wstring value = std::wstring(L"v1|") + instance;
    for (const auto &[name, entry] : packages) {
      value += (entry.owned ? L"\n+" : L"\n-") + name + L"|" + entry.digest;
    }
    return value;
  }

  inline receipt parse_receipt(std::wstring_view value) {
    receipt packages;
    const auto header = serialize({});
    if (!value.starts_with(header)) {
      throw std::runtime_error("Unexpected device receipt");
    }
    value.remove_prefix(header.size());
    while (!value.empty()) {
      const auto delimiter = value.find(L'|');
      if (delimiter == value.npos || delimiter < 3 || value.size() < delimiter + 65 ||
          value[0] != L'\n' || (value[1] != L'+' && value[1] != L'-')) {
        throw std::runtime_error("Malformed package receipt");
      }
      const std::wstring name(value.substr(2, delimiter - 2));
      const std::wstring digest(value.substr(delimiter + 1, 64));
      if (!oem_name(name) || version_for(digest).empty() ||
          !packages.emplace(name, package {digest, value[1] == L'+'}).second) {
        throw std::runtime_error("Invalid or duplicated package receipt");
      }
      value.remove_prefix(delimiter + 65);
    }
    if (packages.empty()) {
      throw std::runtime_error("Missing package receipt");
    }
    return packages;
  }

  enum class state {
    absent,
    ready,
    repair,
    external,
    conflict
  };

  struct inventory {
    std::wstring id;
    std::wstring inf;
    std::wstring digest;
    bool conflict = false;
    bool running = false;
    bool active_interface = false;
    bool missing_metadata = false;

    void check_driver(std::wstring_view provider, std::wstring_view version) {
      const auto expected = version_for(digest);
      if (expected.empty() || (!provider.empty() && provider != L"Soltstlan") || (!version.empty() && version != expected)) {
        conflict = true;
      }
      missing_metadata = provider.empty() || version.empty();
    }

    state classify(const receipt &packages, std::wstring_view binding = {}) const {
      // Only the post-bind wait may tolerate a partially populated driver
      // key. All ownership checks, including rollback, remain mandatory.
      if (conflict || (missing_metadata && (binding.empty() || binding != inf || digest != expected_inf || packages.empty()))) {
        return state::conflict;
      }
      if (id.empty()) {
        return packages.empty() ? state::absent : state::repair;
      }
      const bool healthy = !missing_metadata && digest == expected_inf && running && active_interface;
      if (packages.empty()) {
        return healthy ? state::external : state::conflict;
      }
      const auto package = packages.find(inf);
      if (id != instance || (!inf.empty() && (package == packages.end() || package->second.digest != digest))) {
        return state::conflict;
      }
      return healthy ? state::ready : state::repair;
    }
  };

  struct device_disappeared: std::runtime_error {
    using std::runtime_error::runtime_error;
  };

  // A device can disappear between enumeration and a property read. Throw
  // away that entire snapshot so a duplicate adapter cannot be overlooked.
  template<class Read, class Pause>
  inventory read_inventory(Read read, Pause pause) {
    for (int attempt = 0;; ++attempt) {
      try {
        return read();
      } catch (const device_disappeared &) {
        if (attempt == 3) {
          throw;
        }
        pause();
      }
    }
  }
}  // namespace vda
