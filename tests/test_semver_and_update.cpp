#include "model/SemVer.h"

#include <functional>
#include <stdexcept>
#include <string>

namespace fastsnip_test {
void registerTest(const char* name, std::function<void()> fn);
}

#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        if (!(cond)) {                                                                                \
            throw std::runtime_error(std::string("Assertion failed at line ") + std::to_string(__LINE__) + ": " #cond); \
        }                                                                                             \
    } while (0)

namespace {

using namespace fastsnip;

void testSemVerParsingAndComparison() {
    const auto v100 = SemVer::parse(L"v1.0.0");
    const auto v110 = SemVer::parse(L"1.1.0");
    const auto v111 = SemVer::parse(L"V1.1.1-beta.1");
    const auto v200 = SemVer::parse(L"v2.0");

    CHECK(v100.has_value() && v100->major == 1 && v100->minor == 0 && v100->patch == 0);
    CHECK(v110.has_value() && v110->major == 1 && v110->minor == 1 && v110->patch == 0);
    CHECK(v111.has_value() && v111->major == 1 && v111->minor == 1 && v111->patch == 1);
    CHECK(v200.has_value() && v200->major == 2 && v200->minor == 0 && v200->patch == 0);

    CHECK(*v110 > *v100);
    CHECK(*v111 > *v110);
    CHECK(*v200 > *v111);
    CHECK(!(*v100 > *v100));
    CHECK(v110->toString() == L"1.1.0");

    CHECK(!SemVer::parse(L"").has_value());
    CHECK(!SemVer::parse(L"latest").has_value());
    CHECK(!SemVer::parse(L"v1").has_value());
}

void testReleaseUrlParsingAndThrottle() {
    const auto full = SemVer::parseFromReleaseUrl(L"https://github.com/R0ll1ngSt0ne/fastsnip/releases/tag/v1.2.3");
    CHECK(full.has_value() && *full == (SemVer{1, 2, 3}));

    const auto rel = SemVer::parseFromReleaseUrl(L"/R0ll1ngSt0ne/fastsnip/releases/tag/v2.4.0?ref=latest");
    CHECK(rel.has_value() && *rel == (SemVer{2, 4, 0}));

    CHECK(!SemVer::parseFromReleaseUrl(L"https://github.com/R0ll1ngSt0ne/fastsnip/releases").has_value());

    // 24-hour throttle checks
    const int64_t now = 1800000000;
    CHECK(SemVer::isUpdateCheckDue(0, now));
    CHECK(!SemVer::isUpdateCheckDue(now - 3600 * 12, now));
    CHECK(!SemVer::isUpdateCheckDue(now - 86399, now));
    CHECK(SemVer::isUpdateCheckDue(now - 86400, now));
    CHECK(SemVer::isUpdateCheckDue(now + 1000, now)); // backward clock skew
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("SemVer parsing & comparison", testSemVerParsingAndComparison);
        fastsnip_test::registerTest("GitHub redirect URL parsing & 24h throttle", testReleaseUrlParsingAndThrottle);
    }
} gReg;

} // namespace
