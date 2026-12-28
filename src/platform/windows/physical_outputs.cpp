/**
 * @file src/platform/windows/physical_outputs.cpp
 * @brief Resolve physical targets by libdisplaydevice ID and submit a single CCD path.
 */
#include "physical_outputs.h"

#include "misc.h"

#include <algorithm>
#include <chrono>
#include <display_device/windows/win_api_layer.h>
#include <display_device/windows/win_api_utils.h>
#include <dxgi1_6.h>
#include <future>
#include <mutex>
#include <thread>
#include <wrl/client.h>

namespace physical_outputs {
  namespace {
    using namespace std::chrono_literals;
    using display_device::QueryType;
    using display_device::WinApiLayer;
    using Microsoft::WRL::ComPtr;
    namespace win = display_device::win_utils;
    using Path = DISPLAYCONFIG_PATH_INFO;

    bool same_adapter(LUID a, LUID b) {
      return a.LowPart == b.LowPart && a.HighPart == b.HighPart;
    }

    bool same_target(const Path &a, const Path &b) {
      return a.targetInfo.id == b.targetInfo.id && same_adapter(a.targetInfo.adapterId, b.targetInfo.adapterId);
    }

    const char *connector(const Path &path) {
      DISPLAYCONFIG_TARGET_DEVICE_NAME name {};
      name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(name), path.targetInfo.adapterId, path.targetInfo.id};
      if (DisplayConfigGetDeviceInfo(&name.header) != ERROR_SUCCESS) {
        return nullptr;
      }
      switch (name.outputTechnology) {
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_HDMI:
          return "HDMI";
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EXTERNAL:
          return "DisplayPort";
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED:
          return "eDP";
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DVI:
          return "DVI";
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_HD15:
          return "VGA";
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS:
          return "LVDS";
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL:
          return "Internal";
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER: {
          // Some PCI display adapters do not identify their connector.
          DISPLAYCONFIG_ADAPTER_NAME adapter {};
          adapter.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADAPTER_NAME, sizeof(adapter), path.targetInfo.adapterId, 0};
          if (DisplayConfigGetDeviceInfo(&adapter.header) == ERROR_SUCCESS &&
              _wcsnicmp(adapter.adapterDevicePath, L"\\\\?\\PCI#", 8) == 0) {
            return "Other";
          }
          return nullptr;
        }
        default:
          // In particular, a Miracast or indirect display is never a physical plug.
          return nullptr;
      }
    }

    struct Target {
      Path path {};
      Device device {};
      DISPLAYCONFIG_RATIONAL refresh {};
      DISPLAYCONFIG_RATIONAL preferred_refresh {};
      Mode preferred {};
    };

    unsigned frequency(DISPLAYCONFIG_RATIONAL rate) {
      return detail::millihertz(rate.Numerator, rate.Denominator);
    }

    bool valid(Mode mode) {
      return mode.width && mode.height && mode.millihertz;
    }

    void preferred_mode(Target &target) {
      DISPLAYCONFIG_TARGET_PREFERRED_MODE preferred {};
      preferred.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE, sizeof(preferred), target.path.targetInfo.adapterId, target.path.targetInfo.id};
      if (DisplayConfigGetDeviceInfo(&preferred.header) == ERROR_SUCCESS) {
        target.preferred_refresh = preferred.targetMode.targetVideoSignalInfo.vSyncFreq;
        target.preferred = {preferred.width, preferred.height, frequency(target.preferred_refresh)};
      }
    }

    bool read_mode(Target &target, const std::vector<DISPLAYCONFIG_MODE_INFO> &modes) {
      const auto &path = target.path;
      const auto *source = win::getSourceMode(win::getSourceIndex(path, modes), modes);
      if (!source) {
        return false;
      }
      auto &device = target.device;
      device.primary = win::isPrimary(*source);
      const auto interlaced = [](DISPLAYCONFIG_SCANLINE_ORDERING order) {
        return order == DISPLAYCONFIG_SCANLINE_ORDERING_INTERLACED_UPPERFIELDFIRST ||
               order == DISPLAYCONFIG_SCANLINE_ORDERING_INTERLACED_LOWERFIELDFIRST;
      };
      device.restorable = path.targetInfo.rotation == DISPLAYCONFIG_ROTATION_IDENTITY &&
                          !interlaced(path.targetInfo.scanLineOrdering);
      target.refresh = path.targetInfo.refreshRate;
      const auto index = path.targetInfo.targetModeInfoIdx;
      if (index != DISPLAYCONFIG_PATH_TARGET_MODE_IDX_INVALID) {
        if (index >= modes.size() || modes[index].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_TARGET ||
            modes[index].id != path.targetInfo.id || !same_adapter(modes[index].adapterId, path.targetInfo.adapterId)) {
          return false;
        }
        const auto &signal = modes[index].targetMode.targetVideoSignalInfo;
        device.restorable &= !interlaced(signal.scanLineOrdering);
        if (detail::use_signal_refresh(frequency(target.refresh), frequency(signal.vSyncFreq))) {
          target.refresh = signal.vSyncFreq;
        }
        device.signal = {signal.activeSize.cx, signal.activeSize.cy, frequency(signal.vSyncFreq)};
      }
      device.mode = {source->width, source->height, frequency(target.refresh)};
      return valid(device.mode);
    }

    // CCD lists multiple possible sources for each inactive target. Take the
    // active path or the first eligible path in Windows priority order.
    std::vector<Target> scan(const WinApiLayer &api, QueryType query) {
      const auto data = api.queryDisplayConfig(query);
      if (!data || (query == QueryType::Active && data->m_paths.size() != 1)) {
        return {};
      }
      std::vector<Target> targets;
      for (const auto &path : data->m_paths) {
        const bool active = win::isActive(path);
        const auto *port = win::isAvailable(path) ? connector(path) : nullptr;
        if (!port) {
          if (active) {
            return {};
          }
          continue;
        }
        if (std::ranges::any_of(targets, [&](const Target &entry) { return same_target(entry.path, path); })) {
          if (active) {
            return {};
          }
          continue;
        }
        Target entry;
        entry.path = path;
        auto &device = entry.device;
        device.id = api.getDeviceId(path);
        if (device.id.empty() || std::ranges::any_of(targets, [&](const Target &other) { return other.device.id == device.id; })) {
          return {};
        }
        device.connector = port;
        device.active = active;
        if (active) {
          device.display = api.getDisplayName(path);
          if (device.display.empty() || !read_mode(entry, data->m_modes)) {
            return {};
          }
        }
        targets.emplace_back(std::move(entry));
      }
      return targets;
    }

    bool still_active(const WinApiLayer &api, const Target &previous) {
      // Looking up the old target ID is insufficient. A connected dummy can
      // retain that ID after Windows has reassigned its GDI name to the TV.
      const auto targets = scan(api, QueryType::Active);
      if (targets.size() != 1) {
        return false;
      }
      const auto &now = targets.front();
      return now.device.active && now.device.primary && now.device.display == previous.device.display &&
             now.device.id == previous.device.id && now.device.mode == previous.device.mode &&
             same_target(now.path, previous.path) && now.path.sourceInfo.id == previous.path.sourceInfo.id &&
             same_adapter(now.path.sourceInfo.adapterId, previous.path.sourceInfo.adapterId);
    }

    // Hybrid systems can enumerate the output on the rendering adapter.
    // In that case verify the monitor interface, not the GPU description.
    bool matches_interface(const Target &target, const std::wstring &name, HMONITOR monitor) {
      MONITORINFOEXW info {};
      info.cbSize = sizeof(info);
      if (!GetMonitorInfoW(monitor, &info) || name != info.szDevice) return false;
      DISPLAYCONFIG_TARGET_DEVICE_NAME target_name {};
      target_name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target_name),
                            target.path.targetInfo.adapterId, target.path.targetInfo.id};
      if (DisplayConfigGetDeviceInfo(&target_name.header) != ERROR_SUCCESS || !target_name.monitorDevicePath[0]) return false;
      DISPLAY_DEVICEW device {};
      device.cb = sizeof(device);
      for (DWORD i = 0; EnumDisplayDevicesW(name.c_str(), i, &device, EDD_GET_DEVICE_INTERFACE_NAME); ++i) {
        if ((device.StateFlags & DISPLAY_DEVICE_ACTIVE) && _wcsicmp(target_name.monitorDevicePath, device.DeviceID) == 0) return true;
      }
      return false;
    }

    // Never retain a DXGI object across a topology change. A GDI name alone
    // can be reused immediately for a different output.
    ComPtr<IDXGIOutput> output_for(const Target &target) {
      ComPtr<IDXGIFactory1> factory;
      if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        return {};
      }
      const auto name = platf::from_utf8(target.device.display);
      for (UINT ai = 0;; ++ai) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(ai, &adapter))) {
          return {};
        }
        DXGI_ADAPTER_DESC1 desc {};
        if (FAILED(adapter->GetDesc1(&desc))) {
          return {};
        }
        for (UINT oi = 0;; ++oi) {
          ComPtr<IDXGIOutput> output;
          DXGI_OUTPUT_DESC info {};
          const auto result = adapter->EnumOutputs(oi, &output);
          if (result == DXGI_ERROR_NOT_FOUND) break;
          if (FAILED(result) || FAILED(output->GetDesc(&info))) {
            return {};
          }
          if (info.AttachedToDesktop && info.Monitor && name == info.DeviceName &&
              (same_adapter(desc.AdapterLuid, target.path.sourceInfo.adapterId) || matches_interface(target, name, info.Monitor)) &&
              factory->IsCurrent()) {
            return output;
          }
        }
      }
    }

    std::optional<bool> read_hdr(const WinApiLayer &api, const Path &path, IDXGIOutput *output) {
      const auto state = api.getHdrState(path);
      ComPtr<IDXGIOutput6> modern;
      DXGI_OUTPUT_DESC1 info {};
      if (SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(&modern))) && SUCCEEDED(modern->GetDesc1(&info))) {
        const bool pq = info.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        if (state && pq != (*state == display_device::HdrState::Enabled)) {
          return std::nullopt;  // Windows and the output have not settled yet.
        }
        if (pq || info.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709) {
          return pq;  // A plain SDR sink has no configurable HDR state.
        }
      }
      if (state) {
        return *state == display_device::HdrState::Enabled;
      }
      DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO color {};
      color.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, sizeof(color), path.targetInfo.adapterId, path.targetInfo.id};
      const auto status = DisplayConfigGetDeviceInfo(&color.header);
      if (status == ERROR_NOT_SUPPORTED || (status == ERROR_SUCCESS && !color.advancedColorEnabled)) {
        return false;
      }
      return std::nullopt;
    }

    void add_mode(Device &device, Mode mode) {
      if (valid(mode) && std::ranges::find(device.modes, mode) == device.modes.end()) {
        device.modes.push_back(mode);
      }
    }

    void list_modes(Device &device, IDXGIOutput *output) {
      constexpr auto format = DXGI_FORMAT_R8G8B8A8_UNORM;
      UINT count = 0;
      if (FAILED(output->GetDisplayModeList(format, 0, &count, nullptr)) || !count) {
        return;
      }
      std::vector<DXGI_MODE_DESC> modes(count);
      if (FAILED(output->GetDisplayModeList(format, 0, &count, modes.data()))) {
        return;
      }
      modes.resize(count);
      for (const auto &mode : modes) {
        add_mode(device, {mode.Width, mode.Height, detail::millihertz(mode.RefreshRate.Numerator, mode.RefreshRate.Denominator)});
      }
    }

    DISPLAYCONFIG_RATIONAL refresh_rate(const Target &target, unsigned mhz) {
      for (const auto rate : {target.refresh, target.preferred_refresh}) {
        if (frequency(rate) == mhz) {
          return rate;
        }
      }
      const auto rate = detail::rate(mhz);
      return {rate.numerator, rate.denominator};
    }

    bool set_single(WinApiLayer &api, const Target &target, Mode requested) {
      Path path = target.path;
      DISPLAYCONFIG_MODE_INFO source {};
      source.infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
      source.adapterId = path.sourceInfo.adapterId;
      source.id = path.sourceInfo.id;
      source.sourceMode = {requested.width, requested.height, DISPLAYCONFIG_PIXELFORMAT_32BPP, {0, 0}};

      win::setSourceIndex(path, 0);
      win::setCloneGroupId(path, std::nullopt);
      win::setTargetIndex(path, std::nullopt);
      win::setDesktopIndex(path, std::nullopt);
      if (!target.device.active) {
        path.targetInfo.rotation = DISPLAYCONFIG_ROTATION_IDENTITY;
        path.targetInfo.scaling = DISPLAYCONFIG_SCALING_PREFERRED;
      }
      path.targetInfo.refreshRate = refresh_rate(target, requested.millihertz);
      path.targetInfo.scanLineOrdering = DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
      win::setActive(path);

      // Supply the source mode and refresh together. Windows chooses timing
      // details but cannot substitute a different desktop mode or topology.
      constexpr UINT32 flags = SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_VIRTUAL_MODE_AWARE;
      auto result = api.setDisplayConfig({path}, {source}, flags | SDC_VALIDATE);
      const auto ntsc = detail::ntsc_rate(requested.millihertz);
      if (result == ERROR_BAD_CONFIGURATION && ntsc) {
        path.targetInfo.refreshRate = refresh_rate(target, ntsc);
        result = api.setDisplayConfig({path}, {source}, flags | SDC_VALIDATE);
      }
      if (result != ERROR_SUCCESS || api.getDeviceId(path) != target.device.id) {
        return false;
      }
      return api.setDisplayConfig({path}, {source}, flags | SDC_APPLY) == ERROR_SUCCESS;
    }

    bool settle(WinApiLayer &api, const std::string &id, Mode requested, std::optional<bool> hdr) {
      const auto until = std::chrono::steady_clock::now() + 4s;
      bool changed_hdr = false;
      do {
        const auto targets = scan(api, QueryType::Active);
        if (targets.size() == 1) {
          const auto &target = targets.front();
          if (target.device.id == id && target.device.primary && detail::matches(requested, target.device.mode)) {
            if (auto output = output_for(target)) {
              const auto current = read_hdr(api, target.path, output.Get());
              if (!hdr || current == hdr) {
                return still_active(api, target);
              }
              if (current && !changed_hdr) {
                // Address the freshly resolved target synchronously.
                output.Reset();
                if (!api.getHdrState(target.path) || !still_active(api, target) ||
                    !api.setHdrState(target.path, *hdr ? display_device::HdrState::Enabled : display_device::HdrState::Disabled)) {
                  return false;
                }
                changed_hdr = true;
              }
            }
          }
        }
        std::this_thread::sleep_for(100ms);
      } while (std::chrono::steady_clock::now() < until);
      return false;
    }

    // Own the overlays on their own message thread. The caller can continue
    // handling recovery commands while the labels are visible.
    struct Labels {
      std::vector<HWND> windows;
      HFONT font {};

      ~Labels() {
        for (auto window : windows) {
          DestroyWindow(window);
        }
        if (font) {
          DeleteObject(font);
        }
      }

      bool show(const std::vector<Device> &devices) {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        font = CreateFontW(-42, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        if (!font) {
          return false;
        }
        for (std::size_t index = 0; index < devices.size(); ++index) {
          const auto &device = devices[index];
          if (!device.active) {
            continue;
          }
          if (device.display.empty() || std::ranges::count(devices, device.display, &Device::display) != 1) {
            return false;
          }
          const auto display = platf::from_utf8(device.display);
          DEVMODEW mode {};
          mode.dmSize = sizeof(mode);
          if (!EnumDisplaySettingsW(display.c_str(), ENUM_CURRENT_SETTINGS, &mode)) {
            return false;
          }
          const auto title = std::to_wstring(index + 1) + L"   " + display.substr(display.find_last_of(L'\\') + 1);
          constexpr DWORD style = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW;
          const LONG x = mode.dmPosition.x + static_cast<LONG>(mode.dmPelsWidth) / 2 - 180;
          const LONG y = mode.dmPosition.y + static_cast<LONG>(mode.dmPelsHeight) / 2 - 52;
          const auto window = CreateWindowExW(style, L"STATIC", title.c_str(), WS_POPUP | SS_CENTER | SS_CENTERIMAGE, x, y, 360, 104, nullptr, nullptr, nullptr, nullptr);
          if (!window) {
            return false;
          }
          windows.push_back(window);
          if (!SetLayeredWindowAttributes(window, 0, 240, LWA_ALPHA)) {
            return false;
          }
          SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
          ShowWindow(window, SW_SHOWNOACTIVATE);
          UpdateWindow(window);
        }
        return !windows.empty();
      }
    };
  }  // namespace

  std::vector<Device> enumerate() {
    const WinApiLayer api;
    auto targets = scan(api, QueryType::All);
    std::ranges::sort(targets, {}, [](const Target &entry) { return entry.device.id; });
    std::vector<Device> devices;
    for (auto &target : targets) {
      auto &device = target.device;
      device.name = api.getFriendlyName(target.path);
      if (device.name.empty()) {
        if (const auto edid = display_device::EdidData::parse(api.getEdid(target.path))) {
          device.name = edid->m_manufacturer_id + " " + edid->m_product_code;
        }
      }
      preferred_mode(target);
      add_mode(device, target.preferred);
      if (device.active) {
        device.monitor_path = api.getMonitorDevicePath(target.path);
        add_mode(device, device.mode);
        if (auto output = output_for(target)) {
          device.hdr = read_hdr(api, target.path, output.Get());
          list_modes(device, output.Get());
        } else {
          device.display.clear();
        }
      }
      devices.emplace_back(std::move(device));
    }
    return devices;
  }

  bool unchanged_local_output(const Device &tv) {
    // Avoid opening SetupAPI, reading EDID and enumerating all DXGI modes
    // once a second while idle. This shortcut never authorizes capture.
    if (!tv.primary || tv.monitor_path.empty()) return false;
    const WinApiLayer api;
    const auto data = api.queryDisplayConfig(QueryType::Active);
    if (!data || data->m_paths.size() != 1) return false;
    const auto &path = data->m_paths.front();
    return win::isActive(path) && win::isAvailable(path) && tv.monitor_path == api.getMonitorDevicePath(path) &&
           tv.display == api.getDisplayName(path);
  }

  bool verified(const std::string &id, const std::string &display) {
    if (id.empty() || display.empty()) {
      return false;
    }
    const WinApiLayer api;
    const auto targets = scan(api, QueryType::Active);
    if (targets.size() != 1) {
      return false;
    }
    const auto &target = targets.front();
    return target.device.active && target.device.primary && target.device.id == id && target.device.display == display &&
           output_for(target) && still_active(api, target);
  }

  bool apply(const std::string &id, const Mode &mode, std::optional<bool> hdr) {
    if (id.empty()) {
      return false;
    }
    WinApiLayer api;
    auto targets = scan(api, QueryType::All);
    const auto selected = std::ranges::find_if(targets, [&](const Target &entry) { return entry.device.id == id; });
    if (selected == targets.end()) {
      return false;
    }
    if (!selected->device.active) {
      preferred_mode(*selected);
    }
    const auto requested = detail::resolve(mode, selected->device.active ? selected->device.mode : selected->preferred);
    if (!valid(requested)) {
      return false;
    }
    const bool already_single = selected->device.primary && selected->device.mode == requested &&
                                std::ranges::count_if(targets, [](const Target &entry) { return entry.device.active; }) == 1;
    if (!already_single && !set_single(api, *selected, requested)) {
      return false;
    }
    return settle(api, id, requested, hdr);
  }

  bool identify() {
    static std::mutex mutex;
    static std::jthread overlay;
    const std::lock_guard lock(mutex);
    std::promise<bool> ready;
    auto result = ready.get_future();
    overlay = std::jthread([devices = enumerate(), ready = std::move(ready)](std::stop_token stop) mutable {
      Labels labels;
      const bool shown = labels.show(devices);
      ready.set_value(shown);
      const auto until = std::chrono::steady_clock::now() + 2500ms;
      while (shown && !stop.stop_requested() && std::chrono::steady_clock::now() < until) {
        MSG message {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
          if (message.message == WM_QUIT || message.message == WM_DISPLAYCHANGE) {
            return;
          }
          DispatchMessageW(&message);
        }
        std::this_thread::sleep_for(25ms);
      }
    });
    return result.get();
  }
}  // namespace physical_outputs
