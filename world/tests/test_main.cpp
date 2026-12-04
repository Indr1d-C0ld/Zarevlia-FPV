// Mini framework di test (nessuna dipendenza esterna).
#include "test.hpp"
#include <cstdio>

std::vector<TestCase>& registry() { static std::vector<TestCase> r; return r; }
int g_failures = 0;

int main(int argc, char** argv) {
    int failedTests = 0, run = 0;
    for (auto& t : registry()) {
        if (argc > 1 && std::string(t.name).find(argv[1]) == std::string::npos) continue;
        const int before = g_failures;
        ++run;
        t.fn();
        const bool ok = g_failures == before;
        if (!ok) ++failedTests;
        std::printf("[%s] %s\n", ok ? " OK " : "FAIL", t.name);
    }
    std::printf("\n%d test eseguiti, %d falliti\n", run, failedTests);
    return failedTests == 0 ? 0 : 1;
}
