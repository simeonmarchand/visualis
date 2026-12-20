#include "live/applog.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "operatorharness.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

Q_LOGGING_CATEGORY(lcTestAppLog, "visualis.test.applog")

QString readText(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll());
}

} // namespace

class AppLogTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        m_engine.reset();
        AppLog::stopSession();
        AppLog::setRevealHandlerForTest({});
    }

    void defaultLogPathEndsWithVisualisLog()
    {
        const QString path = AppLog::defaultLogPath();
        QVERIFY(!path.isEmpty());
        QVERIFY2(path.endsWith(QStringLiteral("/Visualis/visualis.log"))
                     || path.endsWith(QStringLiteral("/logs/visualis.log"))
                     || path.endsWith(QStringLiteral("\\logs\\visualis.log")),
                 qPrintable(path));
#ifdef Q_OS_MACOS
        QVERIFY2(path.contains(QStringLiteral("/Library/Logs/Visualis/visualis.log")), qPrintable(path));
#endif
    }

    void capturesInfoAndWarningsSkipsDebugAndForwardsToPreviousHandler()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString logPath = dir.filePath(QStringLiteral("visualis.log"));

        static QStringList forwarded;
        forwarded.clear();
        const QtMessageHandler original = qInstallMessageHandler(
            [](QtMsgType, const QMessageLogContext &, const QString &msg) {
                forwarded << msg;
            });
        auto restoreOriginal = qScopeGuard([original] { qInstallMessageHandler(original); });
        auto stopLog = qScopeGuard([] { AppLog::stopSession(); });

        AppLog log;
        QSignalSpy pathSpy(&log, &AppLog::filePathChanged);
        QVERIFY(log.start(logPath, 4096, 2));
        QCOMPARE(log.filePath(), logPath);
        QCOMPARE(pathSpy.count(), 1);

        qCDebug(lcTestAppLog) << "high-rate debug trace";
        qCInfo(lcTestAppLog) << "command ran: next_slide";
        qCWarning(lcTestAppLog) << "output missing";

        log.stop();
        QVERIFY(log.filePath().isEmpty());
        QCOMPARE(pathSpy.count(), 2);

        qCInfo(lcTestAppLog) << "after stop";

        const QString content = readText(logPath);
        QVERIFY2(!content.contains(QStringLiteral("high-rate debug trace")), qPrintable(content));
        QVERIFY2(content.contains(QStringLiteral("INFO visualis.test.applog: command ran: next_slide")),
                 qPrintable(content));
        QVERIFY2(content.contains(QStringLiteral("WARN visualis.test.applog: output missing")),
                 qPrintable(content));
        QVERIFY2(!content.contains(QStringLiteral("after stop")), qPrintable(content));

        // Previous handler still saw all messages, including debug and post-stop.
        QVERIFY(forwarded.contains(QStringLiteral("high-rate debug trace")));
        QVERIFY(forwarded.contains(QStringLiteral("command ran: next_slide")));
        QVERIFY(forwarded.contains(QStringLiteral("output missing")));
        QVERIFY(forwarded.contains(QStringLiteral("after stop")));
    }

    void startingTwiceDoesNotRecurseAndSwitchesFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString first = dir.filePath(QStringLiteral("first.log"));
        const QString second = dir.filePath(QStringLiteral("second.log"));

        AppLog log;
        QVERIFY(log.start(first));
        qCInfo(lcTestAppLog) << "in first";
        QVERIFY(log.start(second));
        QCOMPARE(log.filePath(), second);
        qCInfo(lcTestAppLog) << "in second";
        log.stop();

        QVERIFY(readText(first).contains(QStringLiteral("in first")));
        QVERIFY(!readText(first).contains(QStringLiteral("in second")));
        QVERIFY(readText(second).contains(QStringLiteral("in second")));
    }

    void normalizesRelativeLogPathToAbsolute()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString oldCwd = QDir::currentPath();
        auto restoreCwd = qScopeGuard([oldCwd] { QDir::setCurrent(oldCwd); });
        QVERIFY(QDir::setCurrent(dir.path()));

        AppLog log;
        QVERIFY(log.start(QStringLiteral("relative/visualis.log")));
        QVERIFY(QFileInfo(log.filePath()).isAbsolute());
        QCOMPARE(QFileInfo(log.filePath()).canonicalFilePath(),
                 QFileInfo(dir.filePath(QStringLiteral("relative/visualis.log"))).canonicalFilePath());
        log.stop();
    }

    void revealRequiresActiveLogAndCallsPlatformHandlerWithExistingFile()
    {
        QString revealed;
        AppLog::setRevealHandlerForTest([&revealed](const QString &path) {
            revealed = path;
            return true;
        });

        AppLog log;
        QVERIFY(!log.reveal());
        QVERIFY(revealed.isEmpty());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString logPath = dir.filePath(QStringLiteral("sub/visualis.log"));
        QVERIFY(log.start(logPath));
        QVERIFY(log.reveal());
        QCOMPARE(revealed, logPath);
        QVERIFY(QFileInfo::exists(logPath));
    }

    // Items going live log only kind, title, and slide position — never lyrics or text body.
    void goingLiveLogsTitleAndSlideWithoutChurchContent()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString logPath = dir.filePath(QStringLiteral("live.log"));

        AppLog log;
        QVERIFY(log.start(logPath));

        visualis::Song song;
        song.id = QUuid::createUuid();
        song.title = QStringLiteral("Amazing Grace");
        visualis::Group verse;
        verse.id = QUuid::createUuid();
        verse.label = QStringLiteral("Verse 1");
        verse.slides = {QStringLiteral("SECRET LYRIC LINE ONE"), QStringLiteral("SECRET LYRIC LINE TWO")};
        song.groups = {verse};

        visualis::ServiceItem textItem;
        textItem.id = QUuid::createUuid();
        textItem.kind = visualis::ServiceItem::Kind::Text;
        textItem.title = QStringLiteral("Welcome Slide");
        textItem.body = QStringLiteral("SECRET ANNOUNCEMENT BODY");

        const visualis::TemplateSet templates = visualis::templateSet({});
        visualis::LiveState live;
        QVERIFY(live.show(visualis::liveSong(song, {}, templates, {}), 0));
        QVERIFY(live.show(visualis::liveItem(textItem, std::nullopt, templates, {}), 0));
        log.stop();

        const QString content = readText(logPath);
        QVERIFY2(content.contains(QStringLiteral("visualis.live: live [library]: \"Amazing Grace\" (slide 1/2)")),
                 qPrintable(content));
        QVERIFY2(content.contains(QStringLiteral("visualis.live: live [text]: \"Welcome Slide\" (slide 1/1)")),
                 qPrintable(content));
        QVERIFY2(!content.contains(QStringLiteral("SECRET LYRIC")), qPrintable(content));
        QVERIFY2(!content.contains(QStringLiteral("SECRET ANNOUNCEMENT")), qPrintable(content));
    }

    // UI smoke test: Help > Reveal Log… reaches AppLog::reveal() with the active log file.
    void helpRevealLogMenuActionRevealsActiveLog()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString logPath = dir.filePath(QStringLiteral("visualis.log"));

        QString revealed;
        AppLog::setRevealHandlerForTest([&revealed](const QString &path) {
            revealed = path;
            return true;
        });

        QVERIFY(initHarness());
        QQuickWindow *window = loadOperatorWindow();
        QObject *action = window->findChild<QObject *>(QStringLiteral("revealLogAction"));
        QVERIFY(action);
        QVERIFY(!action->property("enabled").toBool());

        QVERIFY(AppLog::startSession(logPath));
        QTRY_VERIFY(action->property("enabled").toBool());

        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QCOMPARE(revealed, logPath);
    }
};

QTEST_MAIN(AppLogTest)
#include "tst_applog.moc"
