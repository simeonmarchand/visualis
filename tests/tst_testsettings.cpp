#include <QtTest>

// #234: every test binary gets its own settings, and stays off the real app-data folders, so a
// value left by an earlier run or by the real app can't change a result. This test sets nothing
// itself.
class TestSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void settingsGoToATempFolder()
    {
        const QSettings settings;
        QCOMPARE(settings.format(), QSettings::IniFormat);
        QVERIFY2(settings.fileName().startsWith(QDir::tempPath()), qPrintable(settings.fileName()));
    }

    void standardPathsAreInTestMode()
    {
        QVERIFY(QStandardPaths::isTestModeEnabled());
    }
};

QTEST_GUILESS_MAIN(TestSettingsTest)
#include "tst_testsettings.moc"
