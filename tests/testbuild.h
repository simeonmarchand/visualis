#pragma once

#include <QtGlobal>

// Whether this test was built with AddressSanitizer, which the asan preset enables. GCC and
// MSVC define __SANITIZE_ADDRESS__, and Clang reports asan through __has_feature.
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

// A wall-clock budget of `ms`, tripled under asan. When load on the Mac leaves the test short
// of CPU, asan takes about three times as long as debug (#517).
constexpr qint64 timingBudget(qint64 ms)
{
    return kAddressSanitizer ? 3 * ms : ms;
}
