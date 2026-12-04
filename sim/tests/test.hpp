#pragma once
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

struct TestCase { const char* name; void (*fn)(); };
std::vector<TestCase>& registry();
extern int g_failures;

struct TestRegistrar { TestRegistrar(const char* n, void (*f)()) { registry().push_back({n, f}); } };

#define TEST(name)                                              \
    static void name();                                         \
    static TestRegistrar reg_##name(#name, &name);              \
    static void name()

#define CHECK(cond)                                                                      \
    do { if (!(cond)) { ++g_failures; std::printf("   %s:%d  CHECK(%s)\n", __FILE__, __LINE__, #cond); } } while (0)

#define CHECK_NEAR(a, b, tol)                                                                              \
    do { const double va_ = (a), vb_ = (b);                                                                \
        if (!(std::fabs(va_ - vb_) <= (tol))) { ++g_failures;                                              \
            std::printf("   %s:%d  %s = %g, atteso %g ± %g\n", __FILE__, __LINE__, #a, va_, vb_, (double)(tol)); } } while (0)

#define CHECK_RANGE(v, lo, hi)                                                                              \
    do { const double vv_ = (v);                                                                            \
        if (!(vv_ >= (lo) && vv_ <= (hi))) { ++g_failures;                                                  \
            std::printf("   %s:%d  %s = %g, atteso in [%g, %g]\n", __FILE__, __LINE__, #v, vv_, (double)(lo), (double)(hi)); } } while (0)

#define REPORT(...) std::printf("   · " __VA_ARGS__)
