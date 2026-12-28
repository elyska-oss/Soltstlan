/**
 * @file tools/virtual_display.cpp
 * @brief Manage one Soltstlan root display adapter and its published INFs.
 */
#include "virtual_display_state.h"

#include <algorithm>
#include <bit>
#include <filesystem>
#include <iostream>
#include <memory>
#include <vector>
#include <windows.h>

// Windows types must be visible before the device installation headers.
#include <bcrypt.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <newdev.h>

// Define the device property keys and setup class GUID after initguid.h.
#include <devguid.h>
#include <devpkey.h>

namespace {
  using namespace vda;
  namespace fs = std::filesystem;

  constexpr GUID shared_interface {0xe5bcc234, 0x1e0c, 0x418a, {0xa0, 0xd4, 0xef, 0x8b, 0x75, 0x01, 0x41, 0x4d}};
  constexpr wchar_t registry_key[] = L"SOFTWARE\\Soltstlan\\VirtualDisplayInstaller";
  using device_set = std::unique_ptr<void, decltype(&SetupDiDestroyDeviceInfoList)>;
  using handle = std::unique_ptr<void, decltype(&CloseHandle)>;

  [[noreturn]] void fail(const char *message, DWORD error = GetLastError()) {
    throw std::runtime_error(std::string(message) + " (Windows error " + std::to_string(error) + ")");
  }

  [[noreturn]] void enumeration_error(const char *message, DWORD error = GetLastError()) {
    if (error == ERROR_NO_SUCH_DEVINST) {
      throw device_disappeared(std::string(message) + " (ERROR_NO_SUCH_DEVINST)");
    }
    fail(message, error);
  }

  device_set checked_set(HDEVINFO set) {
    if (set == INVALID_HANDLE_VALUE) {
      fail("Open device set");
    }
    return {set, SetupDiDestroyDeviceInfoList};
  }

  bool administrator() {
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    PSID sid = nullptr;
    BOOL member = FALSE;
    if (!AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &sid)) {
      fail("Get Administrators SID");
    }
    const BOOL success = CheckTokenMembership(nullptr, sid, &member);
    FreeSid(sid);
    return success && member;
  }

  receipt read_receipt() {
    wchar_t value[2048] {};
    DWORD size = sizeof(value);
    const auto error = RegGetValueW(HKEY_LOCAL_MACHINE, registry_key, L"Receipt", RRF_RT_REG_SZ, nullptr, value, &size);
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
      return {};
    }
    if (error != ERROR_SUCCESS) {
      fail("Read adapter receipt", error);
    }
    if (size != sizeof(wchar_t) * (wcslen(value) + 1)) {
      throw std::runtime_error("Invalid adapter receipt");
    }
    return parse_receipt(value);
  }

  void save(const receipt &packages) {
    if (packages.empty()) {
      const auto error = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, registry_key, L"Receipt");
      if (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
        fail("Clear adapter receipt", error);
      }
      return;
    }
    const auto value = serialize(packages);
    const auto error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, registry_key, L"Receipt", REG_SZ, value.c_str(), (value.size() + 1) * sizeof(wchar_t));
    if (error != ERROR_SUCCESS) {
      fail("Save adapter receipt", error);
    }
  }

  fs::path published(const std::wstring &name) {
    if (!oem_name(name)) {
      throw std::runtime_error("Invalid published INF name");
    }
    wchar_t windows[MAX_PATH];
    const auto size = GetWindowsDirectoryW(windows, MAX_PATH);
    if (!size || size >= MAX_PATH) {
      fail("Locate Windows folder");
    }
    return fs::path(windows) / L"INF" / name;
  }

  std::wstring digest(const fs::path &path) {
    handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr), CloseHandle);
    if (file.get() == INVALID_HANDLE_VALUE) {
      const auto error = GetLastError();
      file.release();
      if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        return {};
      }
      fail("Open INF file", error);
    }
    std::vector<BYTE> bytes(65536);
    DWORD size = 0;
    if (!ReadFile(file.get(), bytes.data(), bytes.size(), &size, nullptr)) {
      fail("Read INF file");
    }
    if (!size || size == bytes.size()) {
      throw std::runtime_error("Unexpected INF size");
    }
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
      throw std::runtime_error("Open SHA-256 provider");
    }
    BYTE result[32];
    const auto status = BCryptHash(algorithm, nullptr, 0, bytes.data(), size, result, sizeof(result));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!BCRYPT_SUCCESS(status)) {
      throw std::runtime_error("Hash INF file");
    }
    constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring hash;
    for (const auto byte : result) {
      hash += hex[byte >> 4];
      hash += hex[byte & 15];
    }
    return hash;
  }

  std::wstring property(HDEVINFO set, SP_DEVINFO_DATA &device, const DEVPROPKEY &key, DEVPROPTYPE expected = DEVPROP_TYPE_STRING) {
    DEVPROPTYPE type;
    DWORD size;
    wchar_t value[4096];
    if (!SetupDiGetDevicePropertyW(set, &device, &key, &type, reinterpret_cast<BYTE *>(value), sizeof(value), &size, 0)) {
      if (GetLastError() == ERROR_NOT_FOUND) {
        return {};
      }
      enumeration_error("Read device property");
    }
    if (type != expected || size < sizeof(wchar_t) || size % sizeof(wchar_t) || value[size / sizeof(wchar_t) - 1]) {
      throw std::runtime_error("Unexpected device property");
    }
    return std::wstring(value, size / sizeof(wchar_t) - 1);
  }

  std::wstring device_id(HDEVINFO set, SP_DEVINFO_DATA &device) {
    wchar_t id[MAX_DEVICE_ID_LEN];
    if (!SetupDiGetDeviceInstanceIdW(set, &device, id, MAX_DEVICE_ID_LEN, nullptr)) {
      enumeration_error("Read adapter instance ID");
    }
    return _wcsicmp(id, instance) == 0 ? instance : id;
  }

  bool matches(HDEVINFO set, SP_DEVINFO_DATA &device, bool &conflict) {
    const auto ids = property(set, device, DEVPKEY_Device_HardwareIds, DEVPROP_TYPE_STRING_LIST);
    bool found = false;
    for (const auto *id = ids.c_str(); id < ids.c_str() + ids.size() && *id; id += wcslen(id) + 1) {
      if (_wcsicmp(id, L"Root\\SudoMaker\\SudoVDA") == 0 || _wcsicmp(id, L"SudoVDA") == 0) {
        conflict = true;
      }
      if (_wcsicmp(id, hardware) == 0) {
        found = true;
        if (ids.size() != std::size(hardware) || !IsEqualGUID(device.ClassGuid, GUID_DEVCLASS_DISPLAY)) {
          conflict = true;
        }
      }
    }
    return found;
  }

  inventory inspect_once(const receipt &packages) {
    inventory result;
    for (const auto &[name, entry] : packages) {
      const auto hash = digest(published(name));
      if (!hash.empty() && hash != entry.digest) {
        result.conflict = true;  // Windows reused a published name.
      }
    }
    // Include disabled and disconnected instances. Never register a second
    // adapter just because the first one has no working interface.
    auto all = checked_set(SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES));
    SP_DEVINFO_DATA device {};
    device.cbSize = sizeof(device);
    for (DWORD index = 0; SetupDiEnumDeviceInfo(all.get(), index, &device); ++index) {
      if (!matches(all.get(), device, result.conflict)) {
        if (device_id(all.get(), device) == instance) {
          result.conflict = true;
        }
        continue;
      }
      if (!result.id.empty()) {
        result.conflict = true;
      }
      result.id = device_id(all.get(), device);
      result.inf = property(all.get(), device, DEVPKEY_Device_DriverInfPath);
      std::transform(result.inf.begin(), result.inf.end(), result.inf.begin(), towlower);
      if (!result.inf.empty()) {
        if (!oem_name(result.inf)) {
          result.conflict = true;
          continue;
        }
        result.digest = digest(published(result.inf));
        result.check_driver(property(all.get(), device, DEVPKEY_Device_DriverProvider), property(all.get(), device, DEVPKEY_Device_DriverVersion));
      }
      ULONG flags = 0, problem = 0;
      result.running = CM_Get_DevNode_Status(&flags, &problem, device.DevInst, 0) == CR_SUCCESS &&
                       (flags & DN_STARTED) && !(flags & DN_HAS_PROBLEM);
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS) {
      enumeration_error("Enumerate devices");
    }

    // Apollo and compatible forks can advertise this interface under a
    // different hardware ID. Match the instance used by the host as well.
    auto interfaces = checked_set(SetupDiGetClassDevsW(&shared_interface, nullptr, nullptr, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT));
    for (DWORD index = 0; SetupDiEnumDeviceInfo(interfaces.get(), index, &device); ++index) {
      if (result.active_interface || device_id(interfaces.get(), device) != result.id) {
        result.conflict = true;
      }
      result.active_interface = true;
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS) {
      enumeration_error("Enumerate display interfaces");
    }
    return result;
  }

  inventory inspect(const receipt &packages) {
    return read_inventory([&]() { return inspect_once(packages); }, []() { Sleep(100); });
  }

  void register_device() {
    auto set = checked_set(SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_DISPLAY, nullptr));
    SP_DEVINFO_DATA device {};
    device.cbSize = sizeof(device);
    // A full instance ID with no DICD_GENERATE_ID fails if it already exists.
    if (!SetupDiCreateDeviceInfoW(set.get(), instance, &GUID_DEVCLASS_DISPLAY, nullptr, nullptr, 0, &device)) {
      fail("Create root display adapter");
    }
    std::wstring ids(hardware);
    ids.push_back(L'\0');  // REG_MULTI_SZ has an additional terminator.
    if (!SetupDiSetDeviceRegistryPropertyW(set.get(), &device, SPDRP_HARDWAREID, reinterpret_cast<const BYTE *>(ids.c_str()), (ids.size() + 1) * sizeof(wchar_t))) {
      fail("Set adapter hardware ID");
    }
    if (!SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set.get(), &device)) {
      fail("Register root display adapter");
    }
  }

  device_set open_device(SP_DEVINFO_DATA &device) {
    auto set = checked_set(SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_DISPLAY, nullptr));
    device.cbSize = sizeof(device);
    if (!SetupDiOpenDeviceInfoW(set.get(), instance, nullptr, 0, &device)) {
      fail("Open registered adapter");
    }
    bool conflict = false;
    if (!matches(set.get(), device, conflict) || conflict) {
      throw std::runtime_error("Adapter hardware ID changed");
    }
    return set;
  }

  // Some MinGW import libraries omit these exports despite declaring them.
  template<class Function>
  Function newdev(const char *name) {
    static const auto module = LoadLibraryExW(L"newdev.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto entry = module ? GetProcAddress(module, name) : nullptr;
    if (!entry) {
      fail("Resolve Windows device installation API");
    }
    return std::bit_cast<Function>(entry);
  }

  bool bind_driver(const std::wstring &name) {
    SP_DEVINFO_DATA device {};
    auto set = open_device(device);
    SP_DEVINSTALL_PARAMS_W options {};
    options.cbSize = sizeof(options);
    if (!SetupDiGetDeviceInstallParamsW(set.get(), &device, &options)) {
      fail("Read driver installation parameters");
    }
    options.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
    if (wcscpy_s(options.DriverPath, MAX_PATH, published(name).c_str()) ||
        !SetupDiSetDeviceInstallParamsW(set.get(), &device, &options) ||
        !SetupDiBuildDriverInfoList(set.get(), &device, SPDIT_COMPATDRIVER)) {
      fail("Find compatible published driver");
    }
    SP_DRVINFO_DATA_W driver {};
    driver.cbSize = sizeof(driver);
    if (!SetupDiEnumDriverInfoW(set.get(), &device, SPDIT_COMPATDRIVER, 0, &driver)) {
      fail("Read compatible display driver");
    }
    // Bind only this instance. A hardware-ID-wide update could rebind an
    // independently installed device if another installer runs concurrently.
    BOOL reboot = FALSE;
    const auto install_device = newdev<decltype(&DiInstallDevice)>("DiInstallDevice");
    if (!install_device(nullptr, set.get(), &device, &driver, DIIDFLAG_NOFINISHINSTALLUI, &reboot)) {
      fail("Install display driver");
    }
    return reboot;
  }

  bool remove_device() {
    SP_DEVINFO_DATA device {};
    auto set = open_device(device);
    BOOL reboot = FALSE;
    const auto uninstall_device = newdev<decltype(&DiUninstallDevice)>("DiUninstallDevice");
    if (!uninstall_device(nullptr, set.get(), &device, 0, &reboot)) {
      fail("Remove display adapter");
    }
    return reboot;
  }

  void remove_package(const std::wstring &name, const package &entry) {
    if (!entry.owned) {
      return;
    }
    const auto hash = digest(published(name));
    if (hash.empty()) {
      return;
    }
    if (hash != entry.digest) {
      throw std::runtime_error("Published INF changed, refusing removal");
    }
    // Never use SUOI_FORCEDELETE. A shared package must remain in use.
    if (!SetupUninstallOEMInfW(name.c_str(), 0, nullptr)) {
      fail("Remove owned driver package");
    }
  }

  void cleanup(receipt &packages, const std::wstring &keep = {}) {
    for (auto it = packages.begin(); it != packages.end();) {
      if (it->first == keep) {
        ++it;
        continue;
      }
      remove_package(it->first, it->second);
      it = packages.erase(it);
      save(packages);
    }
  }

  std::wstring stage(const fs::path &inf, receipt &packages) {
    wchar_t destination[MAX_PATH] {};
    const bool added = SetupCopyOEMInfW(inf.c_str(), nullptr, SPOST_PATH, SP_COPY_NOOVERWRITE, destination, MAX_PATH, nullptr, nullptr);
    if (!added && GetLastError() != ERROR_FILE_EXISTS) {
      fail("Stage signed driver package");
    }
    auto name = fs::path(destination).filename().wstring();
    std::transform(name.begin(), name.end(), name.begin(), towlower);
    if (digest(published(name)) != expected_inf) {
      throw std::runtime_error("Published INF does not match source");
    }
    const auto prior = packages.find(name);
    const bool owned = added || (prior != packages.end() && prior->second.owned && prior->second.digest == expected_inf);
    packages[name] = {expected_inf, owned};
    try {
      save(packages);
    } catch (...) {
      if (added) {
        remove_package(name, packages.at(name));
      }
      throw;
    }
    return name;
  }

  void wait_for_driver(const receipt &packages, const std::wstring &name) {
    for (int remaining = 30;; --remaining) {
      const auto now = inspect(packages);
      const auto status = now.classify(packages, name);
      if (status == state::ready && now.inf == name) {
        return;
      }
      if (status == state::conflict) {
        throw std::runtime_error("Conflicting adapter or driver detected during startup");
      }
      if (remaining == 1) {
        throw std::runtime_error(now.missing_metadata ? "Timed out waiting for driver provider or version" : "Timed out waiting for display adapter and interface");
      }
      Sleep(500);
    }
  }

  void rollback(const inventory &before, const receipt &previous, const receipt &packages, bool created, const std::wstring &name) {
    const auto now = inspect(packages);
    if (now.classify(packages) == state::conflict) {
      throw std::runtime_error("Adapter ownership changed during setup");
    }
    if (created && !now.id.empty()) {
      if (remove_device()) {
        throw std::runtime_error("Reboot and retry uninstall to finish rollback");
      }
    } else if (!now.id.empty() && now.inf != before.inf) {
      if (before.inf.empty() || bind_driver(before.inf)) {
        throw std::runtime_error("Retry repair to finish rollback");
      }
    }
    if (!previous.contains(name)) {
      remove_package(name, packages.at(name));
    }
    save(previous);
  }

  int install(const fs::path &inf, const inventory &before, receipt packages) {
    if (_wcsicmp(inf.filename().c_str(), L"SoltstlanVDA.inf") || digest(inf) != expected_inf) {
      throw std::runtime_error("Expected the pinned SoltstlanVDA INF");
    }
    if (before.classify(packages) == state::ready) {
      cleanup(packages, before.inf);
      return 0;
    }
    const auto previous = packages;
    const auto name = stage(inf, packages);
    bool created = false;
    try {
      if (before.id.empty()) {
        register_device();
        created = true;
      }
      if (bind_driver(name)) {
        return ERROR_SUCCESS_REBOOT_REQUIRED;
      }
      wait_for_driver(packages, name);
    } catch (...) {
      try {
        rollback(before, previous, packages, created, name);
      } catch (const std::exception &error) {
        std::cerr << "Rollback incomplete: " << error.what() << '\n';
      }
      throw;
    }
    cleanup(packages, name);
    return 0;
  }

  const char *label(state status) {
    switch (status) {
      case state::absent:
        return "absent";
      case state::ready:
        return "ready";
      case state::repair:
        return "repair";
      case state::external:
        return "external";
      default:
        return "conflict";
    }
  }
}  // namespace

int wmain(int argc, wchar_t **argv) {
  try {
    const std::wstring_view command = argc > 1 ? argv[1] : L"";
    const bool query = command == L"status" && argc == 2;
    const bool add = command == L"install" && argc == 3 && fs::path(argv[2]).is_absolute();
    const bool remove = command == L"uninstall" && argc == 2;
    if (!query && !add && !remove) {
      std::cerr << "Usage: soltstlan-vda status | install <absolute INF path> | uninstall\n";
      return 2;
    }
    handle lock(nullptr, CloseHandle);
    if (!query) {
      if (!administrator()) {
        std::cerr << "Run from an elevated administrator session\n";
        return ERROR_ACCESS_DENIED;
      }
      lock.reset(CreateMutexW(nullptr, FALSE, L"Global\\SoltstlanVdaMaintenance"));
      if (!lock || GetLastError() == ERROR_ALREADY_EXISTS) {
        throw std::runtime_error("Another display maintenance operation may be active");
      }
      SetupSetNonInteractiveMode(TRUE);
    }
    auto packages = read_receipt();
    const auto before = inspect(packages);
    const auto status = before.classify(packages);
    if (query) {
      std::cout << label(status) << '\n';
      return 0;
    }
    if (status == state::conflict || status == state::external) {
      std::cerr << "Refusing to modify an unmanaged or conflicting display adapter\n";
      return 10;
    }
    if (add) {
      return install(argv[2], before, packages);
    }
    if (!before.id.empty() && remove_device()) {
      return ERROR_SUCCESS_REBOOT_REQUIRED;
    }
    cleanup(packages);
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
