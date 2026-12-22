#pragma once

#include <QtTypes>

// Milliseconds the computer has been awake, from some fixed start. It stops during sleep, and setting
// the clock doesn't change it. std::chrono::steady_clock and QElapsedTimer count sleep on a Mac.
qint64 awakeMs();
