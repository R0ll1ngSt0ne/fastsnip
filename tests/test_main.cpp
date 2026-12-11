#include <functional>
#include <iostream>
#include <objbase.h>
#include <string>
#include <vector>

namespace fastsnip_test {

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

void registerTest(const char* name, std::function<void()> fn) {
    registry().push_back({name, std::move(fn)});
}

} // namespace fastsnip_test

int main() {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int passed = 0;
    int failed = 0;

    for (const auto& tc : fastsnip_test::registry()) {
        try {
            tc.fn();
            std::cout << "[PASS] " << tc.name << "\n";
            ++passed;
        } catch (const std::exception& e) {
            std::cerr << "[FAIL] " << tc.name << ": " << e.what() << "\n";
            ++failed;
        } catch (...) {
            std::cerr << "[FAIL] " << tc.name << ": unknown exception\n";
            ++failed;
        }
    }

    if (SUCCEEDED(hr)) CoUninitialize();
    std::cout << "\nSummary: " << passed << " passed, " << failed << " failed.\n";
    return failed == 0 ? 0 : 1;
}
