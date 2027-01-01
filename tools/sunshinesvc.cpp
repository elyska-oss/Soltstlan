/**
 * @file tools/sunshinesvc.cpp
 * @brief Handles launching soltstlan.exe into user sessions as SYSTEM
 */
#define WIN32_LEAN_AND_MEAN
#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

// clang-format off
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <wtsapi32.h>
// clang-format on

// PROC_THREAD_ATTRIBUTE_JOB_LIST is currently missing from MinGW headers
#ifndef PROC_THREAD_ATTRIBUTE_JOB_LIST
  #define PROC_THREAD_ATTRIBUTE_JOB_LIST ProcThreadAttributeValue(13, FALSE, TRUE, FALSE)
#endif

SERVICE_STATUS_HANDLE service_status_handle;
SERVICE_STATUS service_status;
std::filesystem::path module_path;
HANDLE stop_event;
HANDLE session_change_event;

using win_handle_t = std::unique_ptr<void, decltype(&CloseHandle)>;
using descriptor_t = std::unique_ptr<void, decltype(&LocalFree)>;

#define SERVICE_NAME "SoltstlanService"

DWORD WINAPI HandlerEx(DWORD dwControl, DWORD dwEventType, LPVOID, LPVOID) {
  switch (dwControl) {
    case SERVICE_CONTROL_INTERROGATE:
      return NO_ERROR;

    case SERVICE_CONTROL_SESSIONCHANGE:
      // If a new session connects to the console, restart Soltstlan
      // to allow it to spawn inside the new console session.
      if (dwEventType == WTS_CONSOLE_CONNECT) {
        SetEvent(session_change_event);
      }
      return NO_ERROR;

    case SERVICE_CONTROL_PRESHUTDOWN:
      // The system is shutting down
    case SERVICE_CONTROL_STOP:
      // Let SCM know we're stopping in up to 30 seconds
      service_status.dwCurrentState = SERVICE_STOP_PENDING;
      service_status.dwControlsAccepted = 0;
      service_status.dwWaitHint = 30 * 1000;
      SetServiceStatus(service_status_handle, &service_status);

      // Trigger ServiceMain() to start cleanup
      SetEvent(stop_event);
      return NO_ERROR;

    default:
      return ERROR_CALL_NOT_IMPLEMENTED;
  }
}

HANDLE CreateJobObjectForChildProcess() {
  HANDLE job_handle = CreateJobObjectW(nullptr, nullptr);
  if (!job_handle) {
    return nullptr;
  }

  JOBOBJECT_EXTENDED_LIMIT_INFORMATION job_limit_info = {};

  // Kill soltstlan.exe when the final job object handle is closed (which will happen if we terminate unexpectedly).
  // This ensures we don't leave an orphaned soltstlan.exe running with an inherited handle to our log file.
  job_limit_info.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;

  // Allow soltstlan.exe to use CREATE_BREAKAWAY_FROM_JOB when spawning processes to ensure they can to live beyond
  // the lifetime of soltstlansvc.exe. This avoids unexpected user data loss if we crash or are killed.
  job_limit_info.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_BREAKAWAY_OK;

  if (!SetInformationJobObject(job_handle, JobObjectExtendedLimitInformation, &job_limit_info, sizeof(job_limit_info))) {
    CloseHandle(job_handle);
    return nullptr;
  }

  return job_handle;
}

LPPROC_THREAD_ATTRIBUTE_LIST AllocateProcThreadAttributeList(DWORD attribute_count) {
  SIZE_T size = 0;
  InitializeProcThreadAttributeList(nullptr, attribute_count, 0, &size);
  if (!size) {
    return nullptr;
  }

  auto list = (LPPROC_THREAD_ATTRIBUTE_LIST) HeapAlloc(GetProcessHeap(), 0, size);
  if (list == nullptr) {
    return nullptr;
  }

  if (!InitializeProcThreadAttributeList(list, attribute_count, 0, &size)) {
    HeapFree(GetProcessHeap(), 0, list);
    return nullptr;
  }

  return list;
}

void FreeProcThreadAttributeList(LPPROC_THREAD_ATTRIBUTE_LIST list) {
  DeleteProcThreadAttributeList(list);
  HeapFree(GetProcessHeap(), 0, list);
}

HANDLE DuplicateTokenForSession(DWORD console_session_id) {
  HANDLE current_token;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, &current_token)) {
    return nullptr;
  }

  // Duplicate our own LocalSystem token
  HANDLE new_token;
  if (!DuplicateTokenEx(current_token, TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenPrimary, &new_token)) {
    CloseHandle(current_token);
    return nullptr;
  }

  CloseHandle(current_token);

  // Change the duplicated token to the console session ID
  if (!SetTokenInformation(new_token, TokenSessionId, &console_session_id, sizeof(console_session_id))) {
    CloseHandle(new_token);
    return nullptr;
  }

  return new_token;
}

bool HasPrivateLogSecurity(HANDLE file, PSECURITY_DESCRIPTOR required) {
  // CreateFile only applies the supplied descriptor to a new file. Reject
  // existing files unless their owner and protected DACL are also trusted.
  PSID owner = nullptr;
  PACL actual = nullptr;
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  if (GetSecurityInfo(file, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &actual, nullptr, &descriptor) != ERROR_SUCCESS) {
    return false;
  }
  const descriptor_t security {descriptor, LocalFree};
  if (!owner || (!IsWellKnownSid(owner, WinLocalSystemSid) && !IsWellKnownSid(owner, WinBuiltinAdministratorsSid))) {
    return false;
  }

  SECURITY_DESCRIPTOR_CONTROL control;
  DWORD revision;
  PACL expected = nullptr;
  BOOL present, defaulted;
  return GetSecurityDescriptorControl(descriptor, &control, &revision) && (control & SE_DACL_PROTECTED) &&
         GetSecurityDescriptorDacl(required, &present, &expected, &defaulted) && present && expected && actual &&
         actual->AclSize == expected->AclSize && std::memcmp(actual, expected, expected->AclSize) == 0;
}

bool IsTrustedPrivateLogHandle(HANDLE file, PSECURITY_DESCRIPTOR required) {
  BY_HANDLE_FILE_INFORMATION info {};
  return GetFileType(file) == FILE_TYPE_DISK &&
         GetFileInformationByHandle(file, &info) &&
         !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
         info.nNumberOfLinks == 1 &&
         HasPrivateLogSecurity(file, required);
}

bool OpenVerifiedLogForRotation(const std::filesystem::path &path, PSECURITY_DESCRIPTOR required, win_handle_t &out) {
  out.reset();
  const auto file = CreateFileW(path.c_str(), DELETE | FILE_READ_ATTRIBUTES | READ_CONTROL, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return GetLastError() == ERROR_FILE_NOT_FOUND;
  }
  win_handle_t handle {file, CloseHandle};
  if (!IsTrustedPrivateLogHandle(file, required)) {
    return false;
  }
  out = std::move(handle);
  return true;
}

bool DeleteVerifiedLogHandle(HANDLE file) {
  // Use aggregate initialization so <windows.h>'s DeleteFile macro cannot collide with the struct member name.
  FILE_DISPOSITION_INFO disposition {TRUE};
  return SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof(disposition)) != 0;
}

bool RenameVerifiedLogHandle(HANDLE file, const std::wstring &target_name) {
  const std::size_t name_bytes = target_name.size() * sizeof(wchar_t);
  const std::size_t total_bytes = offsetof(FILE_RENAME_INFO, FileName) + name_bytes + sizeof(wchar_t);
  const std::size_t alloc_bytes = total_bytes < sizeof(FILE_RENAME_INFO) ? sizeof(FILE_RENAME_INFO) : total_bytes;
  std::vector<std::byte> buffer(alloc_bytes);
  auto *rename_info = reinterpret_cast<FILE_RENAME_INFO *>(buffer.data());
  // Never replace an unexpected destination entry, and pass a simple file name
  // with RootDirectory = nullptr so the rename stays strictly inside the
  // handle's verified parent directory without re-traversing any path.
  rename_info->ReplaceIfExists = FALSE;
  rename_info->RootDirectory = nullptr;
  rename_info->FileNameLength = static_cast<DWORD>(name_bytes);
  std::memcpy(rename_info->FileName, target_name.data(), name_bytes + sizeof(wchar_t));
  return SetFileInformationByHandle(file, FileRenameInfo, rename_info, static_cast<DWORD>(alloc_bytes)) != 0;
}

bool RotatePrivateLogFiles(const std::filesystem::path &config_dir, PSECURITY_DESCRIPTOR required) {
  // Match logging::retained_log_file_count without pulling Boost.Log into sunshinesvc.
  constexpr std::size_t kRetainedLogFileCount = 5;
  const auto log_name = [](std::size_t generation) -> std::wstring {
    if (generation == 0) {
      return L"soltstlan-service.log";
    }
    return std::format(L"soltstlan-service.log.{}", generation);
  };

  // Open and verify every existing generation exclusively before mutating any file.
  std::array<win_handle_t, kRetainedLogFileCount + 1> handles {
    win_handle_t {nullptr, CloseHandle},
    win_handle_t {nullptr, CloseHandle},
    win_handle_t {nullptr, CloseHandle},
    win_handle_t {nullptr, CloseHandle},
    win_handle_t {nullptr, CloseHandle},
    win_handle_t {nullptr, CloseHandle},
  };
  for (std::size_t generation = 0; generation <= kRetainedLogFileCount; ++generation) {
    if (!OpenVerifiedLogForRotation(config_dir / log_name(generation), required, handles[generation])) {
      return false;
    }
  }

  if (handles[kRetainedLogFileCount]) {
    if (!DeleteVerifiedLogHandle(handles[kRetainedLogFileCount].get())) {
      return false;
    }
    // Close our exclusive handle so NTFS unlinks the oldest log before renaming .4 -> .5.
    handles[kRetainedLogFileCount].reset();
  }

  for (std::size_t generation = kRetainedLogFileCount; generation > 0; --generation) {
    if (!handles[generation - 1]) {
      continue;
    }
    if (!RenameVerifiedLogHandle(handles[generation - 1].get(), log_name(generation))) {
      return false;
    }
    handles[generation - 1].reset();
  }

  return true;
}

HANDLE OpenLogFileHandle(const std::filesystem::path &install_dir) {
  // Pin the real config directory without sharing write/delete access while
  // opening the log. A missing directory is normal before the first launch.
  const auto config_dir = install_dir / L"soltstlan-config";
  const auto directory = CreateFileW(config_dir.c_str(), FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (directory == INVALID_HANDLE_VALUE) {
    return nullptr;
  }
  const win_handle_t config_handle {directory, CloseHandle};
  BY_HANDLE_FILE_INFORMATION info {};
  if (!GetFileInformationByHandle(directory, &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
    return nullptr;
  }

  PSECURITY_DESCRIPTOR descriptor = nullptr;
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;SY)(A;;FA;;;BA)", SDDL_REVISION_1, &descriptor, nullptr)) {
    return nullptr;
  }
  const descriptor_t security {descriptor, LocalFree};

  // Preserve up to five previous verified service logs before opening the current log.
  RotatePrivateLogFiles(config_dir, descriptor);

  SECURITY_ATTRIBUTES attributes {sizeof(attributes), descriptor, TRUE};
  const auto log_path = config_dir / L"soltstlan-service.log";
  const auto file = CreateFileW(log_path.c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES | READ_CONTROL, FILE_SHARE_READ, &attributes, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return nullptr;
  }
  win_handle_t log {file, CloseHandle};

  // OPEN_ALWAYS leaves existing data intact. Truncate only the verified handle.
  if (!IsTrustedPrivateLogHandle(file, descriptor) || !SetEndOfFile(file)) {
    return nullptr;
  }
  return log.release();
}

bool RunTerminationHelper(HANDLE console_token, DWORD pid) {
  auto command = std::format(L"\"{}\" --terminate {}", module_path.native(), pid);

  STARTUPINFOW startup_info = {};
  startup_info.cb = sizeof(startup_info);
  wchar_t desktop[] = L"winsta0\\default";
  startup_info.lpDesktop = desktop;

  // Execute ourselves as a detached process in the user session with the --terminate argument.
  // This will allow us to attach to Soltstlan's console and send it a Ctrl-C event.
  PROCESS_INFORMATION process_info;
  if (!CreateProcessAsUserW(console_token, module_path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT | DETACHED_PROCESS, nullptr, nullptr, &startup_info, &process_info)) {
    return false;
  }

  // Wait for the termination helper to complete
  WaitForSingleObject(process_info.hProcess, INFINITE);

  // Check the exit status of the helper process
  DWORD exit_code;
  const bool terminated = GetExitCodeProcess(process_info.hProcess, &exit_code) && exit_code == 0;

  // Cleanup handles
  CloseHandle(process_info.hProcess);
  CloseHandle(process_info.hThread);

  // If the helper process returned 0, it succeeded
  return terminated;
}

bool LaunchHost(HANDLE console_token, HANDLE job, HANDLE log, const std::filesystem::path &host_path, PROCESS_INFORMATION &process_info) {
  STARTUPINFOEXW startup_info {};
  startup_info.StartupInfo.cb = sizeof(startup_info);
  wchar_t desktop[] = L"winsta0\\default";
  startup_info.StartupInfo.lpDesktop = desktop;

  // Keep attribute values alive until the list is destroyed, including on
  // failure. Each launch has its own job for the current console session.
  using attribute_list_t = std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>, decltype(&FreeProcThreadAttributeList)>;
  const attribute_list_t attributes {AllocateProcThreadAttributeList(2), FreeProcThreadAttributeList};
  if (!attributes || !UpdateProcThreadAttribute(attributes.get(), 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &job, sizeof(job), nullptr, nullptr)) {
    return false;
  }
  startup_info.lpAttributeList = attributes.get();

  // On a fresh installation or an unsafe log path, start without redirection
  // and without handle inheritance. Never use a shared temporary directory.
  if (log) {
    if (!UpdateProcThreadAttribute(attributes.get(), 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &log, sizeof(log), nullptr, nullptr)) {
      return false;
    }
    startup_info.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup_info.StartupInfo.hStdOutput = log;
    startup_info.StartupInfo.hStdError = log;
  }

  const auto install_dir = host_path.parent_path();
  return CreateProcessAsUserW(console_token, host_path.c_str(), nullptr, nullptr, nullptr, log != nullptr, CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, install_dir.c_str(), &startup_info.StartupInfo, &process_info);
}

VOID WINAPI ServiceMain(DWORD, LPTSTR *) {
  service_status_handle = RegisterServiceCtrlHandlerEx(SERVICE_NAME, HandlerEx, nullptr);
  if (service_status_handle == nullptr) {
    // Nothing we can really do here but terminate ourselves
    ExitProcess(GetLastError());
    return;
  }

  // Tell SCM we're starting
  service_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
  service_status.dwServiceSpecificExitCode = 0;
  service_status.dwWin32ExitCode = NO_ERROR;
  service_status.dwWaitHint = 0;
  service_status.dwControlsAccepted = 0;
  service_status.dwCheckPoint = 0;
  service_status.dwCurrentState = SERVICE_START_PENDING;
  SetServiceStatus(service_status_handle, &service_status);

  // Create a manual-reset stop event
  const win_handle_t stop {CreateEventA(nullptr, TRUE, FALSE, nullptr), CloseHandle};
  stop_event = stop.get();
  if (stop_event == nullptr) {
    // Tell SCM we failed to start
    service_status.dwWin32ExitCode = GetLastError();
    service_status.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(service_status_handle, &service_status);
    return;
  }

  // Create an auto-reset session change event
  const win_handle_t session_change {CreateEventA(nullptr, FALSE, FALSE, nullptr), CloseHandle};
  session_change_event = session_change.get();
  if (session_change_event == nullptr) {
    // Tell SCM we failed to start
    service_status.dwWin32ExitCode = GetLastError();
    service_status.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(service_status_handle, &service_status);
    return;
  }

  // The service is installed in <install_dir>\tools.
  const auto install_dir = module_path.parent_path().parent_path();
  const auto host_path = install_dir / L"soltstlan.exe";
  const win_handle_t log {OpenLogFileHandle(install_dir), CloseHandle};

  // Tell SCM we're running (and stoppable now)
  service_status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_PRESHUTDOWN | SERVICE_ACCEPT_SESSIONCHANGE;
  service_status.dwCurrentState = SERVICE_RUNNING;
  SetServiceStatus(service_status_handle, &service_status);

  // Loop every 3 seconds until the stop event is set or soltstlan.exe is running
  while (WaitForSingleObject(stop_event, 3000) != WAIT_OBJECT_0) {
    auto console_session_id = WTSGetActiveConsoleSessionId();
    if (console_session_id == 0xFFFFFFFF) {
      // No console session yet
      continue;
    }

    const win_handle_t console_token {DuplicateTokenForSession(console_session_id), CloseHandle};
    if (!console_token) {
      continue;
    }

    // Job objects cannot span sessions, so we must create one for each process
    const win_handle_t job {CreateJobObjectForChildProcess(), CloseHandle};
    if (!job) {
      continue;
    }

    // Windows can refuse handle inheritance across sessions. Retry with no
    // inherited handles, keeping the same executable, token and job.
    PROCESS_INFORMATION process_info {};
    if (!LaunchHost(console_token.get(), job.get(), log.get(), host_path, process_info) &&
        (!log || !LaunchHost(console_token.get(), job.get(), nullptr, host_path, process_info))) {
      continue;
    }

    bool still_running = false;
    do {
      // Wait for the stop event to be set, soltstlan.exe to terminate, or the console session to change
      const HANDLE wait_objects[] = {stop_event, process_info.hProcess, session_change_event};
      switch (WaitForMultipleObjects(_countof(wait_objects), wait_objects, FALSE, INFINITE)) {
        case WAIT_OBJECT_0 + 2:
          if (WTSGetActiveConsoleSessionId() == console_session_id) {
            // The active console session didn't actually change. Let Soltstlan keep running.
            still_running = true;
            continue;
          }
          [[fallthrough]];
        case WAIT_OBJECT_0:
          // The service is shutting down, so try to gracefully terminate soltstlan.exe.
          // If it doesn't terminate in 20 seconds, we will forcefully terminate it.
          if (!RunTerminationHelper(console_token.get(), process_info.dwProcessId) ||
              WaitForSingleObject(process_info.hProcess, 20000) != WAIT_OBJECT_0) {
            // If it won't terminate gracefully, kill it now
            TerminateProcess(process_info.hProcess, ERROR_PROCESS_ABORTED);
          }
          still_running = false;
          break;

        case WAIT_OBJECT_0 + 1:
          {
            // Soltstlan terminated itself.

            DWORD exit_code;
            if (GetExitCodeProcess(process_info.hProcess, &exit_code) && exit_code == ERROR_SHUTDOWN_IN_PROGRESS) {
              // Soltstlan is asking for us to shut down, so gracefully stop ourselves.
              SetEvent(stop_event);
            }
            still_running = false;
            break;
          }
      }
    } while (still_running);

    CloseHandle(process_info.hThread);
    CloseHandle(process_info.hProcess);
  }

  // Let SCM know we've stopped
  service_status.dwCurrentState = SERVICE_STOPPED;
  SetServiceStatus(service_status_handle, &service_status);
}

// This will run in a child process in the user session
int DoGracefulTermination(DWORD pid) {
  // Attach to Soltstlan's console
  if (!AttachConsole(pid)) {
    return GetLastError();
  }

  // Disable our own Ctrl-C handling
  SetConsoleCtrlHandler(nullptr, TRUE);

  // Send a Ctrl-C event to Soltstlan
  if (!GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0)) {
    return GetLastError();
  }

  return 0;
}

int main(int argc, char *argv[]) {
  static const SERVICE_TABLE_ENTRY service_table[] = {
    {(LPSTR) SERVICE_NAME, ServiceMain},
    {nullptr, nullptr}
  };

  // Check if this is a reinvocation of ourselves to send Ctrl-C to soltstlan.exe
  if (argc == 3 && strcmp(argv[1], "--terminate") == 0) {
    return DoGracefulTermination(atol(argv[2]));
  }

  // Resolve both executables from the service image. Reject failed or
  // truncated paths before dispatching any work as SYSTEM.
  std::wstring image(32768, L'\0');
  const auto length = GetModuleFileNameW(nullptr, image.data(), static_cast<DWORD>(image.size()));
  if (!length) {
    return GetLastError();
  }
  if (length >= image.size()) {
    return ERROR_INSUFFICIENT_BUFFER;
  }
  image.resize(length);
  module_path = image;
  if (!module_path.is_absolute() || !module_path.parent_path().has_filename()) {
    return ERROR_BAD_PATHNAME;
  }

  // Trigger our ServiceMain()
  return StartServiceCtrlDispatcher(service_table);
}
