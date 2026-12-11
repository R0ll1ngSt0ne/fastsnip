#include "app/AppController.h"

#include <windows.h>
#include <objbase.h>
#include <timeapi.h>
#include <string>

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int) {
    // Enforce Per-Monitor DPI Awareness V2 programmatically as well as via embedded manifest
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Single-instance mutex so duplicate launches don't stack hooks or tray icons
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\FastSnipSingleInstanceMutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        return 0;
    }

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    timeBeginPeriod(1);

    const std::wstring cmd = lpCmdLine ? std::wstring(lpCmdLine) : std::wstring{};
    const bool immediateCapture = (cmd.find(L"--capture") != std::wstring::npos);

    int exitCode = 0;
    {
        fastsnip::AppController app(hInstance);
        if (app.initialize(immediateCapture)) {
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
