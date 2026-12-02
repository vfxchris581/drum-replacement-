#include "TestFramework.h"

#include <chrono>
#include <cstring>

int main (int argc, char** argv)
{
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;
    for (auto& t : dretest::registry())
    {
        if (filter != nullptr && std::strstr (t.name, filter) == nullptr) continue;
        const int before = dretest::failures();
        const auto t0 = std::chrono::steady_clock::now();
        std::printf ("[ RUN  ] %s\n", t.name);
        std::fflush (stdout);
        t.fn();
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("[ %s ] %s (%.0f ms)\n", dretest::failures() == before ? " OK " : "FAIL", t.name, ms);
        ++run;
    }
    std::printf ("\n%d tests, %d checks, %d failures\n", run, dretest::checks(), dretest::failures());
    return dretest::failures() == 0 ? 0 : 1;
}
