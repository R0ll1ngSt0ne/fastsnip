#include "app/AppController.h"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <timeapi.h>
#include <filesystem>
#include <string>

namespace {

void parseCommandLine(bool& outCapture, std::wstring& outFilePath) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg(argv[i]);
        if (arg == L"--capture") {
            outCapture = true;
        } else if (!arg.empty() && arg[0] != L'-') {
            std::error_code ec;
            if (std::filesystem::exists(arg, ec)) {
                outFilePath = arg;
            }
        }
    }
    LocalFree(argv);
}

void forwardFileToRunningInstance(const std::wstring& filePath) {
    if (filePath.empty()) return;
    HWND host = FindWindowW(fastsnip::kFastSnipMsgClassName, fastsnip::kFastSnipMsgWindowTitle);
    if (!host) return;
    COPYDATASTRUCT cds{};
    cds.dwData = fastsnip::kFastSnipCopyDataOpenFile;
    cds.cbData = static_cast<DWORD>((filePath.size() + 1) * sizeof(wchar_t));
    cds.lpData = const_cast<wchar_t*>(filePath.c_str());
    SendMessageTimeoutW(host, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds), SMTO_ABORTIFHUNG, 3000, nullptr);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    bool immediateCapture = false;
    std::wstring fileToOpen;
    parseCommandLine(immediateCapture, fileToOpen);

    // Single-instance guard: if FastSnip is already resident in tray, forward any double-clicked .fsnip file via WM_COPYDATA!
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\FastSnipSingleInstanceMutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        forwardFileToRunningInstance(fileToOpen);
        CloseHandle(hMutex);
        return 0;
    }

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    timeBeginPeriod(1);

    int exitCode = 0;
    {
        fastsnip::AppController app(hInstance);
        if (app.initialize(immediateCapture, fileToOpen)) {
            exitCode = app.runMessageLoop();
        }
        app.shutdown();
    }

    timeEndPeriod(1);
    if (SUCCEEDED(comHr)) CoUninitialize();
    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }
    return exitCode;
}
