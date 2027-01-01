#include "library/songusagereportqml.h"
#include "live/songusagestore.h"
#include "menuhelpers.h"
#include "operatorharness.h"

#include <QClipboard>
#include <QFile>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

class TestSongUsageReport : public OperatorHarness
{
    Q_OBJECT

    SongUsageReport *report() const
    {
        return m_engine->singletonInstance<SongUsageReport *>("Visualis.Ui", "SongUsageReport");
    }

    // Records a use of `title` on `day`. The time is 9:00 unless `time` is set, and the use is outside
    // a service unless `service` is set.
    void use(const QString &title, const QDate &day, const QString &number = {}, const QUuid &service = {},
             const QTime &time = {9, 0})
    {
        const SongUsage u{QUuid::createUuid(), QDateTime(day, time), QDateTime(day, time), usageDay(QDateTime(day, time)), m_songs->folder(),
                          {.id = QUuid::createUuidV5(QUuid(), title), .service = service, .title = title, .ccliNumber = number}};
        if (!addSongUsage(*m_songs->library(), {u}).ok())
            qFatal("couldn't add a test entry");
    }

    QQuickWindow *openReport()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        QMetaObject::invokeMethod(window->findChild<QObject *>("songUsageReportAction"), "trigger");
        const QObject *dialog = window->findChild<QObject *>("songUsageDialog");
        if (!QTest::qWaitFor([dialog] { return dialog->property("opened").toBool(); }))
            qFatal("the report didn't open");
        return window;
    }

    QVariantMap song(int row) const { return report()->songs().value(row).toMap(); }

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void theReportStartsWithTheLastSixMonths()
    {
        const QDate today = QDate::currentDate();
        use("Joy", today);
        use("Noel", today.addMonths(-6));
        use("Old", today.addMonths(-6).addDays(-1));
        report()->reset();
        QCOMPARE(report()->from(), today.addMonths(-6).toString(Qt::ISODate));
        QCOMPARE(report()->to(), today.toString(Qt::ISODate));
        QCOMPARE(report()->songs().size(), 2);
    }

    // A library import (#565) can add entries while the report is open.
    void entriesALibraryImportAddsShowInTheOpenReport()
    {
        QVERIFY(report()->setRange("2026-12-01", "2026-12-31"));
        QCOMPARE(report()->songs().size(), 0);
        use("Joy", {2026, 12, 20});
        m_songs->notifyItemsImported();
        QCOMPARE(report()->songs().size(), 1);
    }

    void eachSongHasItsNumberCountAndDates()
    {
        QVERIFY(m_services->createService("Sunday Morning"));
        use("Joy", {2026, 12, 13}, "24016", QUuid::fromString(m_services->openId()));
        use("Joy", {2026, 12, 20}, "24016", QUuid::createUuid());
        use("Noel", {2026, 12, 20});
        QVERIFY(report()->setRange("2026-12-01", "2026-12-31"));
        QCOMPARE(song(0).value("title").toString(), QString("Joy"));
        QCOMPARE(song(0).value("ccliNumber").toString(), QString("24016"));
        QCOMPARE(song(0).value("uses").toInt(), 2);
        QCOMPARE(song(0).value("dates").toString(), QString("Dec 13, 2026; Dec 20, 2026"));
        const QVariantList entries = song(0).value("entries").toList();
        QVERIFY(entries[0].toMap().value("text").toString().endsWith("Sunday Morning"));
        QVERIFY(entries[1].toMap().value("text").toString().endsWith("a deleted service"));
        QCOMPARE(song(1).value("ccliNumber").toString(), QString());
        QCOMPARE(report()->summary(), QString("2 songs, used 3 times. 1 has no CCLI number."));
    }

    void aUseAfterMidnightIsListedUnderItsServicesDay()
    {
        use("Silent Night", {2026, 12, 25}, {}, {}, {0, 30});
        QVERIFY(report()->setRange("2026-12-24", "2026-12-24"));
        QCOMPARE(song(0).value("dates").toString(), QString("Dec 24, 2026"));
        const QString text = song(0).value("entries").toList().first().toMap().value("text").toString();
        QVERIFY2(text.startsWith("Thu, Dec 24, 2026, 12:30") && text.contains("(the next day)"), qPrintable(text));
    }

    // So the operator doesn't take a song that was also sung for one that was only rehearsed.
    void aUseShowsItsFirstAndLastTimes()
    {
        use("Joy", {2026, 12, 20}, {}, {}, {8, 15});
        QVERIFY(report()->setRange("2026-12-20", "2026-12-20"));
        const auto text = [this] { return song(0).value("entries").toList().first().toMap().value("text").toString(); };
        QVERIFY2(text().contains("8:15") && !text().contains("last at"), qPrintable(text()));
        use("Joy", {2026, 12, 20}, {}, {}, {10, 20});
        report()->setRange("2026-12-20", "2026-12-20");
        QVERIFY2(text().contains("8:15") && text().contains("last at 10:20"), qPrintable(text()));
        QCOMPARE(song(0).value("uses").toInt(), 1);
    }

    // Main creates the dialog at launch, so the report loads only when the dialog opens.
    void nothingIsReadBeforeTheReportOpens()
    {
        use("Joy", QDate::currentDate());
        QVERIFY(report()->songs().isEmpty());
        QVERIFY(m_songs->openLibrary(m_songs->folder()));
        QVERIFY(report()->songs().isEmpty());
        report()->reset();
        QCOMPARE(report()->songs().size(), 1);
    }

    void aRangeThatCannotBeReadChangesNothing()
    {
        QVERIFY(report()->setRange("2026-12-01", "2026-12-31"));
        QVERIFY(!report()->setRange("Christmas", "2026-12-31"));
        QVERIFY(!report()->problem().isEmpty());
        QVERIFY(!report()->setRange("2026-12-31", "2026-12-01"));
        QCOMPARE(report()->from(), QString("2026-12-01"));
        QVERIFY(report()->setRange("2026-11-01", "2026-12-31"));
        QCOMPARE(report()->problem(), QString());
    }

    void removingAnEntryKeepsTheOthers()
    {
        use("Joy", {2026, 12, 19});   // a rehearsal
        use("Joy", {2026, 12, 20});
        QVERIFY(report()->setRange("2026-12-01", "2026-12-31"));
        const QString rehearsal = song(0).value("entries").toList().first().toMap().value("id").toString();
        {
            OtherProgram other(m_songs->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!report()->remove(rehearsal));
            QVERIFY(report()->problem().contains("another program"));
            QCOMPARE(song(0).value("uses").toInt(), 2);
        }
        QVERIFY(report()->remove(rehearsal));
        QCOMPARE(report()->problem(), QString());
        QCOMPARE(song(0).value("dates").toString(), QString("Dec 20, 2026"));
    }

    void theCsvHasWhatIsShown()
    {
        use("Joy", {2026, 12, 20}, "24016");
        use("Noel", {2026, 1, 1});
        QVERIFY(report()->setRange("2026-12-01", "2026-12-31"));
        QCOMPARE(report()->suggestedFileName(), QString("Song usage 2026-12-01 to 2026-12-31.csv"));
        const QString path = m_dir.filePath("usage.csv");
        QVERIFY(report()->saveCsv(QUrl::fromLocalFile(path)));
        QTRY_VERIFY(!report()->saving());
        QVERIFY2(report()->saved().contains("usage.csv"), qPrintable(report()->problem()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray csv = file.readAll();
        QVERIFY(csv.contains("Joy,,24016,1,2026-12-20\r\n"));
        QVERIFY(!csv.contains("Noel"));

        QVERIFY(report()->saveCsv(QUrl::fromLocalFile(m_dir.filePath("missing/usage.csv"))));
        QTRY_VERIFY(!report()->saving());
        QVERIFY(!report()->problem().isEmpty());
        QCOMPARE(report()->saved(), QString());
    }

    // File > Song Usage Report… opens the report on the last six months.
    void theMenuItemOpensTheReport()
    {
        use("Joy", QDate::currentDate());
        QQuickWindow *window = openReport();
        QCOMPARE(item(window, "songUsageFrom")->property("text").toString(), report()->from());
        QCOMPARE(item(window, "songUsageSongs")->property("count").toInt(), 1);
        QVERIFY(item(window, "songUsageNoNumber0")->isVisible());
    }

    void typingADateChangesTheRange()
    {
        QQuickWindow *window = openReport();
        QQuickItem *from = item(window, "songUsageFrom");
        from->forceActiveFocus();
        QVERIFY(from->setProperty("text", "2025-01-01"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(report()->from(), QString("2025-01-01"));
    }

    // This is the text that the right-click menu copies (#573).
    void theTextOfTheRows()
    {
        use("Joy", {2026, 12, 13}, "24016");
        use("Joy", {2026, 12, 20}, "24016");
        use("Noel\tNoel", {2026, 12, 20});
        QVERIFY(report()->setRange("2026-12-01", "2026-12-31"));
        QCOMPARE(report()->rowText(0), QString("Joy\t\t24016\t2"));
        QCOMPARE(report()->rowText(2), QString());
        QCOMPARE(report()->allText(), QString("Joy\t\t24016\t2\nNoel Noel\t\tNo CCLI number\t1"));
    }

    void rightClickingASongAndAUse()
    {
        use("Joy", QDate::currentDate(), "24016");
        use("Noel", QDate::currentDate());
        QQuickWindow *window = openReport();
        window->grabWindow();
        const QObject *dialog = window->findChild<QObject *>("songUsageDialog");
        const auto state = [&] { return QVariantList{dialog->property("openSong"), report()->songs().size()}; };
        const auto open = [&](const char *row, const char *menu) {
            return rightClickOpens(window, centreOf(*item(window, row)), window, menu, state);
        };
        QCOMPARE(open("songUsageSong1", "songUsageSongMenu"), QString());
        QCOMPARE(menuTexts(openMenu(window)), QStringList({"Copy", "Copy All", "-", "Show Its Dates"}));
        snapshot(window, "song-usage");
        QVERIFY(chooseFromMenu(window, openMenu(window), "copyMenuCopy"));
        QCOMPARE(QGuiApplication::clipboard()->text(), report()->rowText(1));
        QCOMPARE(open("songUsageSong0", "songUsageSongMenu"), QString());
        QVERIFY(chooseFromMenu(window, openMenu(window), "copyMenuCopyAll"));
        QCOMPARE(QGuiApplication::clipboard()->text(), report()->allText());
        QCOMPARE(open("songUsageSong0", "songUsageSongMenu"), QString());
        QVERIFY(chooseFromMenu(window, openMenu(window), "songUsageDates"));
        QTRY_VERIFY(findItem(window->contentItem(), "songUsageRemove0_0"));
        window->grabWindow();

        QCOMPARE(open("songUsageRemove0_0", "songUsageUseMenu"), QString());
        snapshot(window, "song-use");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(window));
        const auto firstUse = [this] { return report()->songs()[0].toMap()["entries"].toList()[0].toMap()["id"].toString(); };
        const QString clicked = firstUse();
        QCOMPARE(open("songUsageRemove0_0", "songUsageUseMenu"), QString());
        use("Joy", QDate::currentDate().addDays(-1), "24016");
        emit m_songs->itemsImported();   // an earlier use takes the row that was clicked
        QVERIFY(firstUse() != clicked);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);   // the event loop does this in the app
        window->grabWindow();
        QVERIFY(chooseFromMenu(window, openMenu(window), "songUsageRemoveUse"));
        const QObject *question = window->findChild<QObject *>("songUsageRemoveConfirm");
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("entryId").toString(), clicked);
        QCOMPARE(report()->songs().size(), 2);
    }

    void removeAsksAndThenRemovesTheEntry()
    {
        use("Joy", QDate::currentDate());
        QQuickWindow *window = openReport();
        click(window, "songUsageSong0");
        click(window, "songUsageRemove0_0");
        QObject *confirm = window->findChild<QObject *>("songUsageRemoveConfirm");
        QTRY_VERIFY(confirm->property("opened").toBool());
        const QString message = confirm->property("message").toString();
        QVERIFY2(message.contains("every time"), qPrintable(message));
        QCOMPARE(report()->songs().size(), 1);
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QCOMPARE(report()->songs().size(), 0);
    }

    void saveAsCsvWritesTheFile()
    {
        use("Joy", QDate::currentDate());
        QQuickWindow *window = openReport();
        QObject *dialog = window->findChild<QObject *>("songUsageCsvDialog");
        // Set before the click, so the test never writes to the real Documents folder.
        QVERIFY(dialog->setProperty("currentFolder", QUrl::fromLocalFile(m_dir.path())));
        click(window, "songUsageSaveCsv");
        QTRY_VERIFY(dialog->property("visible").toBool());
        const QUrl file = dialog->property("selectedFile").toUrl();
        QCOMPARE(file, QUrl::fromLocalFile(m_dir.filePath(report()->suggestedFileName())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(QFile::exists(file.toLocalFile()));
    }
};

QTEST_MAIN(TestSongUsageReport)
#include "tst_songusagereport.moc"
