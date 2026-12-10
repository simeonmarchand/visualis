#include <QtTest>

#include "testsettings.h"

// #234: every test binary gets its own settings, and stays off the real app-data folders, so a
// value left by an earlier run or by the real app can't change a result. This test sets nothing
// itself.
class TestSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void settingsGoToATempFolder()
    {
        QSettings settings;
        QCOMPARE(settings.format(), QSettings::IniFormat);
        QVERIFY2(testSettingsDir().startsWith(QDir::tempPath()), qPrintable(testSettingsDir()));
        // This binary's own folder, not one shared with other test binaries.
        QVERIFY2(settings.fileName().startsWith(testSettingsDir() + '/'), qPrintable(settings.fileName()));
        settings.setValue("written", true);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }

    void standardPathsAreInTestMode()
    {
        QVERIFY(QStandardPaths::isTestModeEnabled());
    }
};

QTEST_GUILESS_MAIN(TestSettingsTest)
#include "tst_testsettings.moc"
