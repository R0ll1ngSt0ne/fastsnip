#pragma once

#include <cstdint>
#include <string>
#include <windows.h>

namespace fastsnip {

// Manages optional High-integrity (Administrator) elevation and silent Task Scheduler
// logon startup so global PrintScreen hooks work even when elevated Admin windows
// (Task Manager, Raspberry Pi Imager, Admin terminals, installers) have focus.
class ElevationService {
public:
    static constexpr const wchar_t* kScheduledTaskName = L"FastSnipElevatedAutoStart";

    // Returns true if the current process token is elevated (High/System integrity).
    static bool isProcessElevated() noexcept;

    // Returns current Windows user in DOMAIN\User format for per-user Task Scheduler XML.
    static std::wstring currentUserAccount();

    // Pure helper generating the Windows Task Scheduler XML (UTF-16) for silent elevated logon.
    static std::wstring buildScheduledTaskXml(const std::wstring& exePath, const std::wstring& userId);

    // Checks whether the elevated logon scheduled task is currently registered.
    static bool isElevatedAutoStartTaskPresent();

    // Installs or updates the elevated logon scheduled task (requires running elevated).
    static bool installElevatedAutoStartTask(const std::wstring& exePath);

    // Removes the elevated logon scheduled task if present.
    static bool removeElevatedAutoStartTask();

    // Launches a new elevated copy of exePath via UAC ("runas"). Returns true if accepted.
    static bool relaunchElevated(const std::wstring& exePath, const std::wstring& args, HWND ownerHwnd = nullptr);

    // Launches a new unelevated (Medium-integrity) copy of exePath using the desktop shell token.
    static bool relaunchUnelevated(const std::wstring& exePath, const std::wstring& args);

    // Returns the full path of the currently executing binary.
    static std::wstring currentExecutablePath();

    // Waits until the single-instance mutex is released by a closing instance during elevation handoff.
    static bool waitForInstanceHandoff(const wchar_t* mutexName, uint32_t timeoutMs = 4000);
};

} // namespace fastsnip
