#include "app/AppController.h"
#include "review/ReviewSession.h"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <timeapi.h>
#include <filesystem>
#include <string>

namespace {

struct ParsedLaunchArgs {
    bool immediateCapture = false;
    std::wstring filePath;
    std::wstring urlTarget;
    std::wstring reviewManifest;
};

ParsedLaunchArgs parseCommandLine() {
    ParsedLaunchArgs out;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return out;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg(argv[i]);
        if (arg == L"--capture") {
            out.immediateCapture = true;
        } else if ((arg == L"--review" || arg == L"--review-manifest") && i + 1 < argc) {
            out.reviewManifest = argv[++i];
        } else if (arg == L"--url" && i + 1 < argc) {
            out.urlTarget = argv[++i];
        } else if (!arg.empty() && arg[0] != L'-') {
            if (fastsnip::isHttpUrl(arg) || fastsnip::isFileUrl(arg)) {
                out.urlTarget = arg;
            } else {
                std::error_code ec;
                if (std::filesystem::exists(arg, ec)) {
                    out.filePath = arg;
                }
            }
        }
    }
    LocalFree(argv);
    return out;
}

bool sendCopyDataToRunningInstance(ULONG_PTR code, const std::wstring& payload) {
    if (payload.empty()) return true;
    HWND host = FindWindowW(fastsnip::kFastSnipMsgClassName, fastsnip::kFastSnipMsgWindowTitle);
    if (!host) return false;
    DWORD hostPid = 0;
    GetWindowThreadProcessId(host, &hostPid);
    if (hostPid != 0) {
        AllowSetForegroundWindow(hostPid);
    }
    COPYDATASTRUCT cds{};
    cds.dwData = code;
    cds.cbData = static_cast<DWORD>((payload.size() + 1) * sizeof(wchar_t));
    cds.lpData = const_cast<wchar_t*>(payload.c_str());
    DWORD_PTR result = 0;
    const LRESULT sent = SendMessageTimeoutW(host, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds), SMTO_ABORTIFHUNG, 5000, &result);
    return sent != 0 && result != 0;
}

bool forwardArgsToRunningInstance(const ParsedLaunchArgs& args) {
    if (!args.reviewManifest.empty()) {
        return sendCopyDataToRunningInstance(fastsnip::kFastSnipCopyDataOpenReview, args.reviewManifest);
    }
    if (!args.urlTarget.empty()) {
        return sendCopyDataToRunningInstance(fastsnip::kFastSnipCopyDataOpenUrl, args.urlTarget);
    }
    if (!args.filePath.empty()) {
        return sendCopyDataToRunningInstance(fastsnip::kFastSnipCopyDataOpenFile, args.filePath);
    }
    return true;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const ParsedLaunchArgs args = parseCommandLine();

    // Single-instance guard: if FastSnip is already resident in tray, forward files/URLs/review sessions instantaneously via WM_COPYDATA!
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\FastSnipSingleInstanceMutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        const bool accepted = forwardArgsToRunningInstance(args);
        CloseHandle(hMutex);
        return accepted ? 0 : 2;
    }

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    timeBeginPeriod(1);

    int exitCode = 0;
    {
        fastsnip::AppController app(hInstance);
        if (app.initialize(args.immediateCapture, args.filePath, args.urlTarget, args.reviewManifest)) {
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
