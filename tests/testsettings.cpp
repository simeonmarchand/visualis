// Linked into every test binary by visualis_add_test (#234). The macOS CI runner and local runs
// share one login, so without this, tests would read and write the real app's settings and a
// value left by an earlier run could change a result.

#include "testsettings.h"

#include <QCoreApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace {

QTemporaryDir &settingsDir()
{
    static QTemporaryDir dir;   // removed at exit
    return dir;
}

// Runs in QCoreApplication's constructor, before any test makes a QSettings.
void isolateSettings()
{
    QTemporaryDir &dir = settingsDir();
    // An empty path would put settings in the working directory: stop instead.
    if (!dir.isValid())
        qFatal("test settings: no temp folder: %s", qPrintable(dir.errorString()));
    // Without an organization, QSettings files land under "Unknown Organization" with AccessError.
    QCoreApplication::setOrganizationName("VisualisTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    // Keeps tests off the real app-data, config and cache folders. Qt's test-mode folders
    // (~/.qttest on macOS) are shared between runs, so this is a guard, not per-run isolation.
    // This doesn't cover Documents or the home folder, so a test must never call
    // SongLibrary::defaultFolder() or SongLibrary::oldDefaultFolder().
    QStandardPaths::setTestModeEnabled(true);
}

} // namespace

QString testSettingsDir()
{
    return settingsDir().path();
}

Q_COREAPP_STARTUP_FUNCTION(isolateSettings)
