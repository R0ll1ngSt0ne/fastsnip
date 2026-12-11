#include "app/UpdateChecker.h"

#include <windows.h>
#include <winhttp.h>

#include <chrono>
#include <vector>

namespace fastsnip {

namespace {

class WinHttpHandle {
public:
    explicit WinHttpHandle(HINTERNET h = nullptr) noexcept : h_(h) {}
    ~WinHttpHandle() { reset(); }

    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;

    void reset(HINTERNET h = nullptr) noexcept {
        if (h_) WinHttpCloseHandle(h_);
        h_ = h;
    }

    HINTERNET get() const noexcept { return h_; }
    explicit operator bool() const noexcept { return h_ != nullptr; }

private:
    HINTERNET h_ = nullptr;
};

} // namespace

UpdateChecker::UpdateChecker(std::wstring repoOwner, std::wstring repoName, SemVer currentVersion)
    : repoOwner_(std::move(repoOwner)), repoName_(std::move(repoName)), currentVersion_(currentVersion) {}

UpdateChecker::~UpdateChecker() {
    shutdown();
}

void UpdateChecker::shutdown() {
    cancelling_.store(true, std::memory_order_release);
    if (worker_.joinable()) {
        worker_.join();
    }
    inFlight_.store(false, std::memory_order_release);
}

int64_t UpdateChecker::currentEpochSeconds() noexcept {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

bool UpdateChecker::checkAsync(bool isManual, std::function<void(UpdateCheckResult)> onComplete) {
    if (inFlight_.exchange(true, std::memory_order_acq_rel)) {
        return false;
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    cancelling_.store(false, std::memory_order_release);

    worker_ = std::thread([this, isManual, cb = std::move(onComplete)]() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        UpdateCheckResult res = checkSync(isManual);
        inFlight_.store(false, std::memory_order_release);
        if (!cancelling_.load(std::memory_order_acquire) && cb) {
            cb(std::move(res));
        }
    });
    return true;
}

UpdateCheckResult UpdateChecker::checkSync(bool isManual) const {
    UpdateCheckResult res;
    res.currentVersion = currentVersion_;
    res.isManual = isManual;

    const std::wstring ua = L"FastSnip/" + currentVersion_.toString() + L" (Windows)";
    WinHttpHandle session(WinHttpOpen(
        ua.c_str(),
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session) {
        session.reset(WinHttpOpen(
            ua.c_str(),
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0));
    }
    if (!session) return res;

    // Short non-blocking timeouts (resolve 4s, connect 4s, send 4s, receive 5s)
    WinHttpSetTimeouts(session.get(), 4000, 4000, 4000, 5000);

    WinHttpHandle connect(WinHttpConnect(session.get(), L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connect) return res;

    const std::wstring path = L"/" + repoOwner_ + L"/" + repoName_ + L"/releases/latest";
    WinHttpHandle request(WinHttpOpenRequest(
        connect.get(),
        L"HEAD",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE));
    if (!request) return res;

    // Disable automatic redirects so we read the 302 Location header directly (zero API quota, zero HTML body!)
    DWORD disableFeature = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disableFeature, sizeof(disableFeature));

    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        return res;
    }
    if (!WinHttpReceiveResponse(request.get(), nullptr)) {
        return res;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (!WinHttpQueryHeaders(
            request.get(),
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &statusCode,
            &statusSize,
            WINHTTP_NO_HEADER_INDEX)) {
        return res;
    }

    if (statusCode != 301 && statusCode != 302 && statusCode != 307 && statusCode != 308) {
        return res;
    }

    DWORD locBytes = 0;
    WinHttpQueryHeaders(
        request.get(),
        WINHTTP_QUERY_LOCATION,
        WINHTTP_HEADER_NAME_BY_INDEX,
        WINHTTP_NO_OUTPUT_BUFFER,
        &locBytes,
        WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || locBytes < sizeof(wchar_t)) {
        return res;
    }

    std::wstring location(locBytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(
            request.get(),
            WINHTTP_QUERY_LOCATION,
            WINHTTP_HEADER_NAME_BY_INDEX,
            location.data(),
            &locBytes,
            WINHTTP_NO_HEADER_INDEX)) {
        return res;
    }
    while (!location.empty() && location.back() == L'\0') {
        location.pop_back();
    }

    const auto parsed = SemVer::parseFromReleaseUrl(location);
    if (!parsed.has_value()) {
        return res;
    }

    res.success = true;
    res.latestVersion = *parsed;
    const std::wstring expectedPrefix = L"https://github.com/" + repoOwner_ + L"/" + repoName_ + L"/releases/tag/";
    std::wstring resolvedUrl = (location.rfind(L"http", 0) == 0) ? location : (L"https://github.com" + location);
    if (resolvedUrl.rfind(expectedPrefix, 0) != 0) {
        resolvedUrl = expectedPrefix + L"v" + res.latestVersion.toString();
    }
    res.releaseUrl = std::move(resolvedUrl);
    res.updateAvailable = (res.latestVersion > currentVersion_);
    return res;
}

} // namespace fastsnip
