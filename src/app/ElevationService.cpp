#include "app/ElevationService.h"

#include <filesystem>
#include <fstream>
#include <shellapi.h>
#include <sstream>
#include <vector>

namespace fastsnip {

namespace {

std::wstring xmlEscape(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 16);
    for (wchar_t ch : s) {
        switch (ch) {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            case L'\'': out += L"&apos;"; break;
            default: out.push_back(ch); break;
        }
    }
    return out;
}

bool runHiddenProcess(const std::wstring& commandLine, DWORD& exitCodeOut, DWORD timeoutMs = 15000) {
    exitCodeOut = static_cast<DWORD>(-1);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCmd(commandLine.begin(), commandLine.end());
    mutableCmd.push_back(L'\0');

    if (!CreateProcessW(
            nullptr,
            mutableCmd.data(),
            nullptr,
            nullptr,
            FALSE,
            CREATE_NO_WINDOW,
            nullptr,
            nullptr,
            &si,
            &pi)) {
        return false;
    }

    const DWORD waitRc = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (waitRc == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &exitCodeOut);
    } else {
        TerminateProcess(pi.hProcess, 1);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return waitRc == WAIT_OBJECT_0;
}

std::wstring schtasksPath() {
    wchar_t sysDir[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        return std::wstring(sysDir) + L"\\schtasks.exe";
    }
    return L"schtasks.exe";
}

} // namespace

bool ElevationService::isProcessElevated() noexcept {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elev{};
    DWORD retLen = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &retLen);
    CloseHandle(token);
    return ok != FALSE && elev.TokenIsElevated != 0;
}

std::wstring ElevationService::currentExecutablePath() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return (n > 0 && n < MAX_PATH) ? std::wstring(buf, n) : L"";
}

std::wstring ElevationService::currentUserAccount() {
    wchar_t user[256] = {};
    DWORD userLen = 256;
    if (!GetUserNameW(user, &userLen) || userLen == 0) {
        return L"";
    }
    wchar_t domain[256] = {};
    DWORD domLen = GetEnvironmentVariableW(L"USERDOMAIN", domain, 256);
    if (domLen > 0 && domLen < 256) {
        return std::wstring(domain) + L"\\" + std::wstring(user);
    }
    return std::wstring(user);
}

std::wstring ElevationService::buildScheduledTaskXml(const std::wstring& exePath, const std::wstring& userId) {
    const std::wstring escExe = xmlEscape(exePath);
    const std::wstring escUser = xmlEscape(userId);
    const std::wstring workDir = xmlEscape(std::filesystem::path(exePath).parent_path().wstring());

    std::wostringstream oss;
    oss << L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        << L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
        << L"  <RegistrationInfo>\r\n"
        << L"    <Description>Starts FastSnip silently elevated at user logon so PrintScreen works over Administrator windows.</Description>\r\n"
        << L"  </RegistrationInfo>\r\n"
        << L"  <Triggers>\r\n"
        << L"    <LogonTrigger>\r\n"
        << L"      <Enabled>true</Enabled>\r\n";
    if (!escUser.empty()) {
        oss << L"      <UserId>" << escUser << L"</UserId>\r\n";
    }
    oss << L"    </LogonTrigger>\r\n"
        << L"  </Triggers>\r\n"
        << L"  <Principals>\r\n"
        << L"    <Principal id=\"Author\">\r\n";
    if (!escUser.empty()) {
        oss << L"      <UserId>" << escUser << L"</UserId>\r\n";
    }
    oss << L"      <LogonType>InteractiveToken</LogonType>\r\n"
        << L"      <RunLevel>HighestAvailable</RunLevel>\r\n"
        << L"    </Principal>\r\n"
        << L"  </Principals>\r\n"
        << L"  <Settings>\r\n"
        << L"    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\r\n"
        << L"    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\r\n"
        << L"    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\r\n"
        << L"    <AllowHardTerminate>false</AllowHardTerminate>\r\n"
        << L"    <StartWhenAvailable>false</StartWhenAvailable>\r\n"
        << L"    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>\r\n"
        << L"    <AllowStartOnDemand>true</AllowStartOnDemand>\r\n"
        << L"    <Enabled>true</Enabled>\r\n"
        << L"    <Hidden>false</Hidden>\r\n"
        << L"    <RunOnlyIfIdle>false</RunOnlyIfIdle>\r\n"
        << L"    <WakeToRun>false</WakeToRun>\r\n"
        << L"    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\r\n"
        << L"    <Priority>7</Priority>\r\n"
        << L"  </Settings>\r\n"
        << L"  <Actions Context=\"Author\">\r\n"
        << L"    <Exec>\r\n"
        << L"      <Command>" << escExe << L"</Command>\r\n";
    if (!workDir.empty()) {
        oss << L"      <WorkingDirectory>" << workDir << L"</WorkingDirectory>\r\n";
    }
    oss << L"    </Exec>\r\n"
        << L"  </Actions>\r\n"
        << L"</Task>\r\n";
    return oss.str();
}

bool ElevationService::isElevatedAutoStartTaskPresent() {
    DWORD exitCode = 1;
    const std::wstring cmd = L"\"" + schtasksPath() + L"\" /Query /TN \"" + kScheduledTaskName + L"\"";
    return runHiddenProcess(cmd, exitCode, 6000) && exitCode == 0;
}

bool ElevationService::installElevatedAutoStartTask(const std::wstring& exePath) {
    if (exePath.empty()) return false;
    const std::wstring xml = buildScheduledTaskXml(exePath, currentUserAccount());

    wchar_t tempDir[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, tempDir) == 0) return false;
    const std::wstring xmlPath = std::wstring(tempDir) + L"fastsnip_elevated_task_" + std::to_wstring(GetCurrentProcessId()) + L".xml";

    {
        std::ofstream ofs(xmlPath, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;
        // Write UTF-16 LE BOM + content required by schtasks /XML
        const uint8_t bom[2] = {0xFF, 0xFE};
        ofs.write(reinterpret_cast<const char*>(bom), 2);
        ofs.write(reinterpret_cast<const char*>(xml.data()), static_cast<std::streamsize>(xml.size() * sizeof(wchar_t)));
        if (!ofs.good()) return false;
    }

    DWORD exitCode = 1;
    const std::wstring cmd =
        L"\"" + schtasksPath() + L"\" /Create /TN \"" + kScheduledTaskName + L"\" /XML \"" + xmlPath + L"\" /F";
    const bool ran = runHiddenProcess(cmd, exitCode, 15000);

    std::error_code ec;
    std::filesystem::remove(xmlPath, ec);
    return ran && exitCode == 0;
}

bool ElevationService::removeElevatedAutoStartTask() {
    DWORD exitCode = 1;
    const std::wstring cmd = L"\"" + schtasksPath() + L"\" /Delete /TN \"" + kScheduledTaskName + L"\" /F";
    const bool ran = runHiddenProcess(cmd, exitCode, 10000);
    // Treat already-absent task cleanly as success
    return ran && (exitCode == 0 || !isElevatedAutoStartTaskPresent());
}

bool ElevationService::relaunchElevated(const std::wstring& exePath, const std::wstring& args, HWND ownerHwnd) {
    if (exePath.empty()) return false;
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOASYNC;
    sei.hwnd = ownerHwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = exePath.c_str();
    sei.lpParameters = args.empty() ? nullptr : args.c_str();
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) != FALSE;
}

bool ElevationService::relaunchUnelevated(const std::wstring& exePath, const std::wstring& args) {
    if (exePath.empty()) return false;

    // Duplicate the unelevated desktop shell (explorer.exe) token to spawn a Medium-integrity instance
    // with full command-line argument support (official Windows pattern).
    HWND shellWnd = GetShellWindow();
    if (!shellWnd) return false;

    DWORD shellPid = 0;
    GetWindowThreadProcessId(shellWnd, &shellPid);
    if (shellPid == 0) return false;

    // Enable SeIncreaseQuotaPrivilege on our elevated token so CreateProcessWithTokenW succeeds.
    HANDLE myToken = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &myToken)) {
        TOKEN_PRIVILEGES tp{};
        if (LookupPrivilegeValueW(nullptr, SE_INCREASE_QUOTA_NAME, &tp.Privileges[0].Luid)) {
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(myToken, FALSE, &tp, sizeof(tp), nullptr, nullptr);
        }
        CloseHandle(myToken);
    }

    HANDLE shellProc = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, shellPid);
    if (!shellProc) return false;

    HANDLE shellToken = nullptr;
    HANDLE dupToken = nullptr;
    bool launched = false;
    if (OpenProcessToken(shellProc, TOKEN_DUPLICATE, &shellToken)) {
        if (DuplicateTokenEx(
                shellToken,
                TOKEN_ASSIGN_PRIMARY | TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID,
                nullptr,
                SecurityImpersonation,
                TokenPrimary,
                &dupToken)) {
            std::wstring cmdLine = L"\"" + exePath + L"\"";
            if (!args.empty()) {
                cmdLine += L" " + args;
            }
            std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
            mutableCmd.push_back(L'\0');

            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            const std::wstring workDir = std::filesystem::path(exePath).parent_path().wstring();
            if (CreateProcessWithTokenW(
                    dupToken,
                    LOGON_WITH_PROFILE,
                    exePath.c_str(),
                    mutableCmd.data(),
                    0,
                    nullptr,
                    workDir.empty() ? nullptr : workDir.c_str(),
                    &si,
                    &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                launched = true;
            }
            CloseHandle(dupToken);
        }
        CloseHandle(shellToken);
    }
    CloseHandle(shellProc);
    return launched;
}

bool ElevationService::waitForInstanceHandoff(const wchar_t* mutexName, uint32_t timeoutMs) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    while (GetTickCount64() < deadline) {
        HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, mutexName);
        if (!h) return true;
        CloseHandle(h);
        Sleep(50);
    }
    return false;
}

} // namespace fastsnip
