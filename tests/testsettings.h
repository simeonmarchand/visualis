#pragma once

#include <QString>

// The temp folder this test binary's QSettings write to (#234). testsettings.cpp sets it up for
// every test before any test code runs; tests that check what reached the settings read it.
QString testSettingsDir();
