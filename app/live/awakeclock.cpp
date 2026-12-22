#include "live/awakeclock.h"

#include <QtSystemDetection>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <realtimeapiset.h>
#else
#include <time.h>
#endif

qint64 awakeMs()
{
#if defined(Q_OS_WIN)
    ULONGLONG ticks = 0;   // of 100 ns
    QueryUnbiasedInterruptTime(&ticks);
    return qint64(ticks / 10'000);
#else
#ifdef Q_OS_DARWIN
    constexpr clockid_t kClock = CLOCK_UPTIME_RAW;
#else
    constexpr clockid_t kClock = CLOCK_MONOTONIC;
#endif
    timespec t{};
    clock_gettime(kClock, &t);
    return qint64(t.tv_sec) * 1000 + t.tv_nsec / 1'000'000;
#endif
}
