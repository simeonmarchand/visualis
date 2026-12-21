#pragma once

#include <QtGlobal>

// Whether this test was built with AddressSanitizer (the asan preset). GCC and MSVC define
// __SANITIZE_ADDRESS__; Clang reports asan through __has_feature.
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define VISUALIS_TEST_ASAN
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(VISUALIS_TEST_ASAN)
inline constexpr bool kAddressSanitizer = true;
#else
inline constexpr bool kAddressSanitizer = false;
#endif
#undef VISUALIS_TEST_ASAN

// A wall-clock budget of `ms`, three times as long under asan. Once a loaded Mac starves the
// work of CPU, asan's slowdown shows: about three times debug's time (#517).
constexpr qint64 timingBudget(qint64 ms)
{
    return kAddressSanitizer ? 3 * ms : ms;
}
