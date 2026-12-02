// Minimal self-registering test framework (no external dependency).
#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace dretest
{

struct TestCase { const char* name; std::function<void()> fn; };

inline std::vector<TestCase>& registry() { static std::vector<TestCase> r; return r; }
inline int& failures() { static int f = 0; return f; }
inline int& checks() { static int c = 0; return c; }

struct Registrar { Registrar (const char* n, std::function<void()> f) { registry().push_back ({ n, std::move (f) }); } };

inline void check (bool ok, const char* expr, const char* file, int line, const std::string& msg = {})
{
    ++checks();
    if (! ok)
    {
        ++failures();
        std::printf ("    FAIL %s:%d  %s  %s\n", file, line, expr, msg.c_str());
    }
}

} // namespace dretest

#define DRE_CONCAT2(a, b) a##b
#define DRE_CONCAT(a, b) DRE_CONCAT2 (a, b)
#define TEST(name) \
    static void DRE_CONCAT (test_, __LINE__)(); \
    static dretest::Registrar DRE_CONCAT (reg_, __LINE__) (name, DRE_CONCAT (test_, __LINE__)); \
    static void DRE_CONCAT (test_, __LINE__)()
#define CHECK(e) dretest::check ((e), #e, __FILE__, __LINE__)
#define CHECK_MSG(e, m) dretest::check ((e), #e, __FILE__, __LINE__, (m))
#define CHECK_NEAR(a, b, tol) dretest::check (std::abs ((double) (a) - (double) (b)) <= (tol), #a " ~ " #b, __FILE__, __LINE__, \
                                              std::to_string ((double) (a)) + " vs " + std::to_string ((double) (b)))
