#pragma once

#include <string_view>

namespace VDISPLAY {
  // Preserve DXGI's high-performance ordering among equal candidates. An
  // adapter does not need an active output to render an indirect display.
  inline int adapterPriority(std::wstring_view name, unsigned vendor, bool software, std::wstring_view configured, std::string_view encoder) {
    if (!configured.empty()) {
      return name == configured ? 3 : 0;
    }
    if (software || vendor == 0x1414) {
      return 0;
    }
    const std::string_view backend = vendor == 0x10de ? "nvenc" :
                                     vendor == 0x8086 ? "quicksync" :
                                     vendor == 0x1002 ? "amdvce" : "";
    if (backend.empty()) {
      return 0;
    }
    return backend == encoder ? 2 : 1;
  }

  // A target ID is unique on its adapter, not across the desktop.
  inline bool matchesTarget(const auto &target, const auto &added) {
    return target.id == added.TargetId &&
           target.adapterId.HighPart == added.AdapterLuid.HighPart &&
           target.adapterId.LowPart == added.AdapterLuid.LowPart;
  }

  // Add may reuse an existing GUID or reserve a connector before monitor
  // arrival fails. Never adopt another session or roll back a live monitor.
  inline bool addWithRollback(auto available, auto add, auto rollback) {
    if (!available()) {
      return false;
    }
    if (add()) {
      return true;
    }
    if (available()) {
      rollback();
    }
    return false;
  }
}  // namespace VDISPLAY
