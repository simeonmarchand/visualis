#pragma once

#include <QtCore/qtestsupport_core.h>
#include <QtGlobal>

#include <chrono>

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

// Raises QTRY's default wait from 5 s to 20 s for the rest of the test binary, or to 60 s under asan.
// The media preflight, deck watch, backup, restore, library import and export, and missing-media
// search run on QThread::LowPriority threads, and a loaded Mac starves those threads. Waits on
// them have taken almost 10 s (#547). A binary that waits on that work calls this from
// initTestCase(), so no wait in it needs its own timeout. A QTRY that fails waits three times its
// bound before it reports, which is 60 s, or 180 s under asan. Keep the bound well under QTest's
// 300 s limit per test function. QTest::qWaitFor without a timeout gets the same default, but
// QSignalSpy::wait() stays at 5 s, so give spy waits on this work their own timeout.
inline void allowForLowPriorityThreads()
{
    QTest::defaultTryTimeout.store(std::chrono::milliseconds(timingBudget(20000)));
}
