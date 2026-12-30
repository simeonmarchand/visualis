#include "library/medialibrary.h"
#include "library/missingmediasearch.h"
#include "library/songeditor.h"
#include "live/cuttext.h"
#include "live/preservicecheckqml.h"
#include "media/mediaresolve.h"
#include "service/servicestore.h"
#include "template/overrides.h"

#include <QElapsedTimer>
#include <QImage>
#include <QQmlComponent>
#include <QSemaphore>
#include <QSettings>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <algorithm>
#include <functional>
#include <memory>

#include "contrast.h"
#include "fakecloud.h"
#include "operatorharness.h"
#include "testbuild.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The missing-media preflight in the service list (#100): it runs when a service opens and on
// demand, on a worker, and marks the items whose media is missing or damaged.
class ServicePreflightTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QSettings().remove("media/searchFolders");
        QVERIFY(initHarness());
        m_media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QVERIFY(m_media);
    }

    void cleanup() { m_engine.reset(); }

    void aDeletedFileMarksItsItemWhenTheServiceOpens()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QVERIFY(m_services->addMedia(service, ids[1], "Cross", -1));
        QVERIFY(QFile::remove(pathOf(ids[1])));

        QVERIFY(m_services->openService(m_services->openId()));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(item(0).value("mediaWarnings").toString(), QString());
        const QString warning = item(1).value("mediaWarnings").toString();
        QVERIFY2(warning.contains("Cross.png") && warning.contains("missing"), qPrintable(warning));
        QVERIFY(item(1).value("canRelink").toBool());
        QCOMPARE(m_services->preflightSummary(), QStringLiteral("1 item has missing or damaged media."));
    }

    // #631: a file that is still in iCloud is late. It isn't missing. The check never reads it, because that
    // would download it and could hang.
    void aFileStillInICloudIsAWarningUntilItArrives()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        MediaDownload *download = useCloud(cloud);
        const auto decoded = std::make_shared<std::atomic_int>(0);
        m_services->setMediaDecode([decoded](const QString &, MediaAsset::Kind) { ++*decoded; return QString(); });
        const QString id = importImages({"Sunrise.png"})[0];
        cloud->remove({pathOf(id)});
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), id, "Sunrise", -1));
        const QString waiting = "\"Sunrise.png\" is still in iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it.";
        QTRY_COMPARE(m_services->preflightWaiting(), waiting);
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
        QCOMPARE(item(0).value("mediaWarnings").toString(), QString());
        QCOMPARE(m_media->inCloudText(id), waiting);   // the tiles know before the first download run
        QCOMPARE(decoded->load(), 0);
        QCOMPARE(cloud->readsOf(pathOf(id)), 0);
        QVERIFY(!download->running());

        // Another program downloads it while the check's result shows.
        cloud->arrive(pathOf(id));
        QTRY_COMPARE(m_services->preflightWaiting(), QString());
        QTRY_COMPARE(decoded->load(), 1);   // and now it's verified
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
        QCOMPARE(m_media->inCloudText(id), QString());
        QVERIFY(!cloud->onGuiThread);
    }

    void aFileThatCouldntBeDownloadedIsAProblemThatNamesIt()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        MediaDownload *download = useCloud(cloud);
        const QString id = importImages({"Sunrise.png"})[0];
        cloud->remove({pathOf(id)});
        cloud->breakFile(pathOf(id), false);
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), id, "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightWaiting().isEmpty());
        download->start();
        const QString failed = "\"Sunrise.png\" couldn't be downloaded from iCloud. Check the internet connection.";
        QTRY_COMPARE(m_services->preflightSummary(), failed);
        QCOMPARE(m_services->preflightWaiting(), QString());
        QCOMPARE(item(0).value("mediaWarnings").toString(), failed);
        QVERIFY(!item(0).value("canRelink").toBool());
        QCOMPARE(m_media->inCloudText(id), failed);

        // Checking again doesn't change that.
        QTRY_VERIFY(!download->running());
        QVERIFY(m_services->runPreflight(m_services->openId()));
        QTRY_COMPARE(m_services->report(), "Checked the media in \"Easter Sunday\": " + failed);

        cloud->repairAll();
        download->start();
        QTRY_COMPARE(m_services->preflightSummary(), QString());
        QCOMPARE(item(0).value("mediaWarnings").toString(), QString());
    }

    // The line from Check media updates with its result while it still shows. Otherwise it would contradict the
    // callout above it.
    void theChecksLineFollowsAFileThatFailsAndThenArrives()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        MediaDownload *download = useCloud(cloud);
        const QString id = checkOneLateFile(cloud);
        cloud->breakFile(pathOf(id), false);
        download->start();
        QTRY_COMPARE(m_services->report(), QString("Checked the media in \"Easter Sunday\": \"Sunrise.png\" couldn't be "
                                                   "downloaded from iCloud. Check the internet connection."));
        QTRY_VERIFY(!download->running());
        cloud->repairAll();
        download->start();
        QTRY_COMPARE(m_services->report(), QString("Checked the media in \"Easter Sunday\": nothing is missing or damaged."));
    }

    void theChecksLineFollowsAFileThatArrives()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        useCloud(cloud);
        cloud->arrive(pathOf(checkOneLateFile(cloud)));
        QTRY_COMPARE(m_services->report(), QString("Checked the media in \"Easter Sunday\": nothing is missing or damaged."));
    }

    // Choosing another file for the item changes the result too.
    void theChecksLineFollowsARelink()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), ids[0], "Sunrise", -1));
        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(m_services->runPreflight(m_services->openId()));
        QTRY_COMPARE(m_services->report(),
                     QString("Checked the media in \"Easter Sunday\": 1 item has missing or damaged media."));
        // The new file isn't verified yet, so nobody knows whether it's fine.
        const auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) { gate->acquire(); return QString(); });
        const QString before = m_services->report();
        QVERIFY(m_services->relinkItem(m_services->openId(), item(0).value("id").toString(), ids[1]));
        const QString during = m_services->report();
        gate->release(10);
        QCOMPARE(during, before);
        QTRY_COMPARE(m_services->report(), QString("Checked the media in \"Easter Sunday\": nothing is missing or damaged."));
    }

    void aCheckLineThatWasClosedOrReplacedIsLeftAlone_data()
    {
        QTest::addColumn<QString>("how");
        for (const char *how : {"closed", "replaced", "an edit wasn't saved", "another service opened"})
            QTest::newRow(how) << QString(how);
    }
    void aCheckLineThatWasClosedOrReplacedIsLeftAlone()
    {
        QFETCH(QString, how);
        const auto cloud = std::make_shared<FakeCloud>();
        useCloud(cloud);
        const QString id = checkOneLateFile(cloud);
        if (how == "closed")
            m_services->clearReport();
        else if (how == "replaced")
            QVERIFY(!m_services->runPreflight(QUuid::createUuid().toString()));   // says that the service is gone
        else if (how == "an edit wasn't saved")
            m_services->reportLiveReferenceNotSaved("John 3:16");   // the only place that still shows what was typed
        else
            QVERIFY(m_services->createService("Christmas"));
        const QString line = m_services->report();
        QCOMPARE(line.contains("iCloud"), how == "another service opened");
        cloud->arrive(pathOf(id));
        QTRY_COMPARE(m_media->inCloudText(id), QString());
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->report(), line);
    }

    void aMessageDuringACheckIsKept_data()
    {
        QTest::addColumn<bool>("open");
        QTest::newRow("the open service") << true;
        QTest::newRow("another service") << false;
    }
    // The field has gone back to the stored reference, so only the message still shows what was typed.
    void aMessageDuringACheckIsKept()
    {
        QFETCH(bool, open);
        const QString id = importImages({"Sunrise.png"})[0];
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, id, "Sunrise", -1));
        if (!open)
            QVERIFY(m_services->createService("Christmas"));
        QTRY_VERIFY(!m_services->preflightChecking());
        const auto gate = std::make_shared<QSemaphore>();
        const auto decoded = std::make_shared<std::atomic_int>(0);
        m_services->setMediaDecode([gate, decoded](const QString &, MediaAsset::Kind) {
            gate->acquire();
            ++*decoded;
            return QString();
        });
        QVERIFY(m_services->runPreflight(easter));
        QCOMPARE(m_services->report(), QString("Checking the media in \"Easter Sunday\"…"));
        m_services->reportLiveReferenceNotSaved("John 3:16");
        const QString message = m_services->report();
        gate->release(10);
        QTRY_COMPARE(decoded->load(), 1);
        QTRY_VERIFY(!m_services->preflightChecking());
        QTest::qWait(100);   // the check's result would replace the message now
        QCOMPARE(m_services->report(), message);

        // The next check has the line again.
        QVERIFY(m_services->runPreflight(easter));
        QTRY_COMPARE(m_services->report(), QString("Checked the media in \"Easter Sunday\": nothing is missing or damaged."));
    }

    // The tiles' update and the check's own update arrive together, so the service list computes its problems
    // once.
    void aFileFoundInICloudGivesOneUpdate()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        useCloud(cloud);
        const QString id = importImages({"Sunrise.png"})[0];
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), id, "Sunrise", -1));
        const auto updatesOfACheck = [this] {
            if (!QTest::qWaitFor([this] { return !m_services->preflightChecking(); }))
                return -1;
            QSignalSpy updates(m_services, &ServiceList::preflightChanged);
            m_services->runPreflight(m_services->openId());
            return QTest::qWaitFor([this] { return !m_services->preflightChecking(); }) ? int(updates.size()) : -1;
        };
        const int whenHere = updatesOfACheck();
        QVERIFY(whenHere > 0);
        cloud->remove({pathOf(id)});
        QCOMPARE(updatesOfACheck(), whenHere);
        QVERIFY(!m_media->inCloudText(id).isEmpty());
    }

    // The pre-service check lists a late file as a warning and a failed one as a problem. Only the failed one
    // counts. Both lines disappear when the files arrive while the check is open.
    void thePreserviceCheckTellsALateFileFromAFailedOne()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        MediaDownload *download = useCloud(cloud);
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        auto *check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck");
        QVERIFY(check);
        const auto mediaLines = [check] {
            QStringList lines;
            for (const QVariant &l : check->property("lines").toList()) {
                const QString text = l.toMap().value("text").toString();
                if (text.contains("iCloud") || text.contains("All media"))
                    lines << l.toMap().value("status").toString() + ": " + text;
            }
            return lines;
        };
        QVERIFY(m_services->createService("Easter Sunday"));
        for (const QString &id : ids)
            QVERIFY(m_services->addMedia(m_services->openId(), id, "Picture", -1));
        const QStringList allHere{"ok: All media present and verified."};
        QTRY_COMPARE(mediaLines(), allHere);
        const int others = check->property("problems").toInt();   // no displays or MIDI here

        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(window);
        QObject *dialog = window->findChild<QObject *>("preserviceDialog");
        QVERIFY(dialog);
        cloud->remove({pathOf(ids[0]), pathOf(ids[1])});
        cloud->breakFile(pathOf(ids[1]), false);
        QVERIFY(QMetaObject::invokeMethod(dialog, "check"));
        const QString late = "warning: \"Sunrise.png\" is still in iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it.";
        QTRY_COMPARE(mediaLines(), QStringList{"warning: 2 files are still in iCloud: \"Sunrise.png\" and \"Cross.png\". "
                                               "Visualis downloads them before the date of a service that uses them, or when you pick them."});
        QCOMPARE(check->property("problems").toInt(), others);

        // One download has failed, and the other file is still in iCloud.
        m_media->setInCloud({{hashOf(ids[0]), MediaStatus::NotDownloaded}, {hashOf(ids[1]), MediaStatus::DownloadFailed}});
        QTRY_COMPARE(mediaLines(), (QStringList{"problem: \"Cross.png\" couldn't be downloaded from iCloud. "
                                                "Check the internet connection.", late}));
        QCOMPARE(check->property("problems").toInt(), others + 1);
        QTRY_VERIFY(dialog->property("opened").toBool());
        snapshot(window, "preservice-check-in-icloud");

        cloud->repairAll();
        download->start();
        QTRY_COMPARE(mediaLines(), allHere);
        QCOMPARE(check->property("problems").toInt(), others);
    }

    // iCloud may create a file's placeholder only after the check ran, for example on a new Mac.
    void aMissingFileThatTurnsUpInICloudIsntMissing()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        MediaDownload *download = useCloud(cloud);
        const QString id = importImages({"Sunrise.png"})[0], path = pathOf(id);
        QVERIFY(QFile::rename(path, path + ".away"));
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), id, "Sunrise", -1));
        QTRY_VERIFY(item(0).value("canRelink").toBool());
        QTRY_VERIFY(!m_services->preflightChecking());

        QVERIFY(QFile::rename(path + ".away", path));
        cloud->remove({path});
        cloud->breakFile(path, false);
        download->start();
        QTRY_COMPARE(m_services->preflightSummary(),
                     QString("\"Sunrise.png\" couldn't be downloaded from iCloud. Check the internet connection."));
        QVERIFY(!item(0).value("canRelink").toBool());
        const QVariantMap background = m_services->slidesFor(0).first().toMap().value("background").toMap();
        QCOMPARE(background.value("trouble").toString(), QString());   // no red badge beside the cloud mark
    }

    // The file has left iCloud's list by the time the check ends.
    void aMissingFileThatArrivesDuringTheCheckIsCheckedAgain()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        MediaDownload *download = useCloud(cloud);
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        const QString path = pathOf(ids[0]);
        QVERIFY(QFile::rename(path, path + ".away"));
        const auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) { gate->acquire(); return QString(); });
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), ids[0], "Sunrise", -1));
        QVERIFY(m_services->addMedia(m_services->openId(), ids[1], "Cross", -1));
        QTRY_VERIFY(item(0).value("canRelink").toBool());
        QVERIFY(m_services->preflightChecking());   // the second file is still being decoded

        QVERIFY(QFile::rename(path + ".away", path));
        cloud->remove({path});
        download->start();
        QTRY_COMPARE(cloud->readsOf(path), 1);
        QTRY_VERIFY(!download->running());
        QCOMPARE(m_media->inCloudText(ids[0]), QString());
        QVERIFY(m_services->preflightChecking());
        gate->release(10);
        QTRY_VERIFY(!item(0).value("canRelink").toBool());
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
    }

    // Check media gives the same result on a service that isn't open.
    void checkMediaOnAnotherServiceNamesTheFilesInICloud()
    {
        const auto cloud = std::make_shared<FakeCloud>();
        useCloud(cloud);
        const QString id = importImages({"Sunrise.png"})[0];
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, id, "Sunrise", -1));
        QVERIFY(m_services->createService("Christmas"));
        QTRY_VERIFY(!m_services->preflightChecking());
        cloud->remove({pathOf(id)});
        QVERIFY(m_services->runPreflight(easter));
        QTRY_COMPARE(m_services->report(), QString("Checked the media in \"Easter Sunday\": \"Sunrise.png\" is still in "
                                                   "iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it."));
        QVERIFY(!m_media->inCloudText(id).isEmpty());
        QCOMPARE(m_services->preflightWaiting(), QString());   // the open service doesn't use it
    }

    // #354. The pre-service check lists the open service's media and readings with the displays
    // and MIDI, and updates when the service changes.
    void thePreserviceCheckFollowsTheOpenService()
    {
        auto *check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck");
        QVERIFY(check);
        // The area's first line, which has its heading.
        const auto line = [check](const QString &heading) {
            for (const QVariant &l : check->property("lines").toList()) {
                if (l.toMap().value("heading") == heading)
                    return l.toMap();
            }
            return QVariantMap();
        };
        QCOMPARE(line("Media").value("text").toString(), QStringLiteral("Not checked: no service is open."));
        QVERIFY(!line("Displays").isEmpty());
        QVERIFY(!line("MIDI").isEmpty());

        const QStringList ids = importImages({"Sunrise.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Sunrise", -1));
        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(m_services->addScripture(easter, "John 3:16"));
        check->run();   // the same media check as the service menu's Check media
        QTRY_VERIFY2(m_services->report().contains("Checked the media in \"Easter Sunday\""),
                     qPrintable(m_services->report()));
        QTRY_COMPARE(line("Media").value("status").toString(), QStringLiteral("problem"));
        QCOMPARE(line("Media").value("text").toString(), QStringLiteral("1 item has missing or damaged media."));
        QCOMPARE(line("Scripture").value("status").toString(), QStringLiteral("problem"));
        QVERIFY2(line("Scripture").value("text").toString().startsWith("John 3:16: no text."),
                 qPrintable(line("Scripture").value("text").toString()));
        QCOMPARE(line("Decks").value("status").toString(), QStringLiteral("skipped"));
        QCOMPARE(line("Planning Center").value("text").toString(),
                 QStringLiteral("Not checked: the service wasn't imported from Planning Center."));
        QVERIFY(check->property("problems").toInt() >= 2);

        QVERIFY(m_services->createService("Christmas"));
        QTRY_COMPARE(line("Media").value("status").toString(), QStringLiteral("ok"));
        QCOMPARE(line("Scripture").value("status").toString(), QStringLiteral("skipped"));
    }

    // A slide with too much text is a problem until someone shortens the text (#583). Disabled slides don't
    // show, so they don't count. The slide numbers match the ones on Show's tiles.
    void thePreserviceCheckListsCutText()
    {
        auto *check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck");
        const auto textLines = [check] {
            QStringList lines;
            bool inArea = false;
            for (const QVariant &l : check->property("lines").toList()) {
                const QVariantMap map = l.toMap();
                if (const QString heading = map.value("heading").toString(); !heading.isEmpty())
                    inArea = heading == "Slide text";
                if (inArea)
                    lines << map.value("status").toString() + ": " + map.value("text").toString();
            }
            return lines;
        };
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QTRY_COMPARE(textLines(), QStringList{"skipped: Not checked: the service has no slides with text."});

        const QString tooLong = QStringList(60, "far too many words for one slide").join('\n');
        QVERIFY(m_songs->createFromPaste("Long Song", kLyrics));
        const QString songId = m_songs->selectedId();
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        const std::unique_ptr<SongEditor> editor(qobject_cast<SongEditor *>(component.create()));
        QVERIFY2(editor, qPrintable(component.errorString()));
        editor->setSongId(songId);
        editor->applyLyrics("Verse 1\nshort\n\nVerse 2\n" + tooLong + "\n\nVerse 3\nshort\n\nVerse 4\n" + tooLong);
        QVERIFY(editor->flush());
        QVERIFY(m_services->addSong(songId));
        QTRY_COMPARE(textLines(), QStringList{"problem: Long Song: text is cut off on slides 2 and 4."});
        const int problems = check->problems();

        const QString verse2 = m_services->slidesFor(0).value(1).toMap().value("slideKey").toString();
        QVERIFY(editor->selectSlidesOf(songId, {verse2}));
        editor->setSlideEnabled(false);
        QVERIFY(editor->flush());
        QTRY_COMPARE(textLines(), QStringList{"problem: Long Song: text is cut off on slide 3."});

        editor->applyLyrics("Verse 1\nshort\n\nVerse 2\nshorter\n\nVerse 3\nshort\n\nVerse 4\nshorter");
        QVERIFY(editor->flush());
        QTRY_COMPARE(textLines(), QStringList{"ok: All slide text fits."});
        QCOMPARE(check->problems(), problems - 1);

        // A draft that CutText is measuring for Edit isn't part of the service's text.
        auto *cutText = m_engine->singletonInstance<CutText *>("Visualis.Ui", "CutText");
        QTRY_VERIFY(!cutText->busy());
        Content draft;
        draft.regions["main"].text = "a draft";
        cutText->answerFor(draft);
        QVERIFY(m_services->addHeader(service, "Offering"));   // the check looks again
        QVERIFY(cutText->busy());
        QCOMPARE(textLines(), QStringList{"ok: All slide text fits."});
    }

    // The audience never sees a lower third that goes only to the livestream, so its text isn't checked.
    void thePreserviceCheckSkipsTextOnlyOnTheLivestream()
    {
        auto *check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck");
        const auto says = [check](const QString &text) {
            const QVariantList lines = check->lines();
            return std::any_of(lines.cbegin(), lines.cend(),
                               [&](const QVariant &l) { return l.toMap().value("text").toString() == text; });
        };
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addText(service, "Speaker", QStringList(60, "far too many words for one slide").join('\n')));
        const QString id = item(0).value("id").toString();
        QVERIFY(m_services->setItemTemplate(service, id, builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)));
        QTRY_VERIFY(says("Speaker: text is cut off on slide 1."));
        QVERIFY(m_services->setItemLowerThirdRoute(service, id, "livestream"));
        QTRY_VERIFY(says("Not checked: the service has no slides with text."));
        QVERIFY(!says("Speaker: text is cut off on slide 1."));
    }

    // #528: when the operator deletes a song while its service is open, the preflight reports it
    // right away. The item stays a song until the service loads again, so Edit still names the
    // song and says it's gone, as tst_editmodeentry checks.
    void aSongDeletedFromTheOpenServiceIsReported()
    {
        const QStringList songs = makeSongs({"Amazing Grace", "Holy Spirit"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addSong(songs[1]));

        QVERIFY(m_songs->removeSong(songs[0]));
        QCOMPARE(item(0).value("kind").toString(), QStringLiteral("song"));
        QVERIFY2(item(0).value("missing").toString().contains("isn't in the library"),
                 qPrintable(item(0).value("missing").toString()));
        QCOMPARE(item(1).value("missing").toString(), QString());
        QCOMPARE(m_services->preflightSummary(),
                 QStringLiteral("1 item shows nothing: its song or presentation isn't in the library."));
    }

    // #421. When the preflight finds a file missing, the search restores it from a search
    // folder that has it, and the item's warning clears. The operator does nothing.
    void aMissingFileInASearchFolderIsRestoredAfterThePreflight()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QTemporaryDir folder;
        QVERIFY(QFile::copy(pathOf(ids[1]), folder.filePath("Cross.png")));
        auto *search = m_engine->singletonInstance<MissingMediaSearch *>("Visualis.Ui", "MissingMediaSearch");
        QVERIFY(search->addFolder(QUrl::fromLocalFile(folder.path())));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QVERIFY(m_services->addMedia(service, ids[1], "Cross", -1));
        QTRY_VERIFY(!m_services->preflightChecking());
        const QString file = pathOf(ids[1]);
        QVERIFY(QFile::remove(file));

        QVERIFY(m_services->runPreflight(service));
        QTRY_COMPARE(m_services->report(), QStringLiteral("Restored 1 missing file from the search folders."));
        QVERIFY(QFile::exists(file));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
        QCOMPARE(item(1).value("mediaWarnings").toString(), QString());
    }

    // The message is the only place on screen that still shows what was typed (#631). The restored file shows
    // in the callout and on its item.
    void aSearchKeepsTheMessageAboutAnUnsavedEdit()
    {
        const QString id = importImages({"Sunrise.png"})[0], file = pathOf(id);
        QTemporaryDir folder;
        QVERIFY(QFile::copy(file, folder.filePath("Sunrise.png")));
        auto *search = m_engine->singletonInstance<MissingMediaSearch *>("Visualis.Ui", "MissingMediaSearch");
        QVERIFY(search->addFolder(QUrl::fromLocalFile(folder.path())));
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), id, "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(QFile::remove(file));

        QSignalSpy searched(search, &MissingMediaSearch::finished);
        QVERIFY(m_services->runPreflight(m_services->openId()));
        m_services->reportLiveReferenceNotSaved("John 3:16");
        const QString message = m_services->report();
        QTRY_COMPARE(searched.size(), 1);
        QCOMPARE(m_services->report(), message);
        QCOMPARE(search->report(), QStringLiteral("Restored 1 missing file from the search folders."));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
        QCOMPARE(m_services->report(), message);
    }

    // A search that restores one file and can't copy another says so once. The check its
    // restore starts again doesn't copy the failed file a second time (a full disk would fill
    // again) or replace the line. Check media does try it again: the operator may have fixed it.
    void aFailedCopyIsntRetriedByTheRestoresOwnRecheck()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QTemporaryDir folder;
        QVERIFY(QFile::copy(pathOf(ids[0]), folder.filePath("Sunrise.png")));
        QVERIFY(QFile::copy(pathOf(ids[1]), folder.filePath("Cross.png")));
        const QString unreadable = folder.filePath("Cross.png");
        QVERIFY(QFile::setPermissions(unreadable, QFileDevice::Permissions{}));
        const auto readable = qScopeGuard([&] { QFile::setPermissions(unreadable, QFileDevice::ReadOwner | QFileDevice::WriteOwner); });
        auto *search = m_engine->singletonInstance<MissingMediaSearch *>("Visualis.Ui", "MissingMediaSearch");
        QVERIFY(search->addFolder(QUrl::fromLocalFile(folder.path())));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QVERIFY(m_services->addMedia(service, ids[1], "Cross", -1));
        QTRY_VERIFY(!m_services->preflightChecking());
        const QString cross = pathOf(ids[1]);
        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(QFile::remove(cross));

        QSignalSpy searched(search, &MissingMediaSearch::finished);
        QVERIFY(m_services->runPreflight(service));
        const QString both = QStringLiteral(
            "Restored 1 missing file from the search folders; 1 missing file couldn't be put back.");
        QTRY_COMPARE(m_services->report(), both);
        QTRY_VERIFY(!m_services->preflightChecking());   // the recheck the restore started
        QVERIFY(!search->searching());
        QCOMPARE(searched.size(), 1);
        QCOMPARE(m_services->report(), both);

        QVERIFY(QFile::setPermissions(unreadable, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QVERIFY(m_services->runPreflight(service));
        QTRY_COMPARE(m_services->report(), QStringLiteral("Restored 1 missing file from the search folders."));
        QVERIFY(QFile::exists(cross));
    }

    // A file the folders don't have is reported once. Rerunning the check doesn't search
    // again until the folders change.
    void aMissingFileNotInTheSearchFoldersIsSaidOnce()
    {
        const QStringList ids = importImages({"Cross.png"});
        QTemporaryDir folder;
        auto *search = m_engine->singletonInstance<MissingMediaSearch *>("Visualis.Ui", "MissingMediaSearch");
        QVERIFY(search->addFolder(QUrl::fromLocalFile(folder.path())));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Cross", -1));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(QFile::remove(pathOf(ids[0])));

        QSignalSpy searched(search, &MissingMediaSearch::finished);
        QVERIFY(m_services->runPreflight(service));
        QTRY_COMPARE(m_services->report(), QStringLiteral("1 missing file wasn't in the search folders."));
        QVERIFY(m_services->runPreflight(service));
        QTRY_COMPARE(m_services->report(),
                     QStringLiteral("Checked the media in \"Easter Sunday\": 1 item has missing or damaged media."));
        QVERIFY(!search->searching());
        QCOMPARE(searched.size(), 1);
    }

    // On demand: a file that went after the service opened is found when asked.
    void checkingAgainFindsAFileThatWentSinceOpening()
    {
        const QStringList ids = importImages({"Sunrise.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());

        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(m_services->runPreflight(service));
        QTRY_COMPARE(m_services->preflightSummary(), QStringLiteral("1 item has missing or damaged media."));
        // The report line says so too: the banner is hidden on the Services page (#466).
        QTRY_COMPARE(m_services->report(),
                     QStringLiteral("Checked the media in \"Easter Sunday\": 1 item has missing or damaged media."));
    }

    // A service opened before Check media on the open one ended: the check's "Checking…"
    // line goes at once, and the new service's own check, when it ends, leaves alone what
    // the line says by then (#466).
    void openingAnotherServiceDuringCheckMediaDropsItsReport()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addMedia(christmas, ids[1], "Cross", -1));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightChecking());

        auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) {
            gate->tryAcquire(1, 5000);
            return QString();
        });
        QVERIFY(m_services->runPreflight(easter));
        QCOMPARE(m_services->report(), QStringLiteral("Checking the media in \"Easter Sunday\"…"));
        QVERIFY(m_services->renameService(easter, "Easter Morning"));   // the line still names it as it was
        QVERIFY(m_services->openService(christmas));
        QVERIFY(m_services->preflightChecking());   // Christmas's own check, held at the gate
        QCOMPARE(m_services->report(), QString());

        QVERIFY(!m_services->renameService(QUuid::createUuid().toString(QUuid::WithoutBraces), "Advent"));
        const QString since = m_services->report();
        QVERIFY(!since.isEmpty());
        gate->release(10);
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->report(), since);
    }

    // The operator can close what a check found, but not its "Checking…" line, for the open service
    // and for one that isn't open (#619).
    void onlyACheckMediaResultCloses()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Sunrise", -1));
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addMedia(christmas, ids[1], "Cross", -1));
        QTRY_VERIFY(!m_services->preflightChecking());

        auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) {
            gate->tryAcquire(1, 5000);
            return QString();
        });
        QQuickWindow *window = loadOperatorWindow();
        showServiceList(window);
        for (const auto &[service, title] : {std::pair{christmas, "Christmas"}, std::pair{easter, "Easter Sunday"}}) {
            const QString checking = QStringLiteral("Checking the media in \"%1\"…").arg(title);
            const QString checked = QStringLiteral("Checked the media in \"%1\": nothing is missing or damaged.").arg(title);
            QVERIFY(m_services->runPreflight(service));
            QCOMPARE(m_services->report(), checking);
            QVERIFY(m_services->reportInProgress());
            m_services->clearReport();
            QCOMPARE(m_services->report(), checking);
            QTRY_VERIFY(shown(window, "servicesReport"));
            QVERIFY(!shown(window, "servicesReportClose"));

            gate->release(1);
            QTRY_COMPARE(m_services->report(), checked);
            QVERIFY(!m_services->reportInProgress());
            QTRY_VERIFY(shown(window, "servicesReportClose"));
            m_services->clearReport();
            QCOMPARE(m_services->report(), QString());
        }
    }

    // A message that replaced "Checking…" can be closed, and the check still says what it found (#619).
    void aMessageDuringCheckMediaCloses()
    {
        const QStringList ids = importImages({"Sunrise.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightChecking());

        auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) {
            gate->tryAcquire(1, 5000);
            return QString();
        });
        QVERIFY(m_services->runPreflight(easter));
        m_services->reportLiveReferenceNotSaved("John 3:16");
        QVERIFY(!m_services->reportInProgress());
        m_services->clearReport();
        QCOMPARE(m_services->report(), QString());
        gate->release(1);
        QTRY_COMPARE(m_services->report(),
                     QStringLiteral("Checked the media in \"Easter Sunday\": nothing is missing or damaged."));
    }

    // The open service's Check media and a closed row's: the later request has the report
    // line, whichever check ends last (#466).
    void theLaterCheckMediaHasTheReportLine()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Sunrise", -1));
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addMedia(christmas, ids[1], "Cross", -1));
        QTRY_VERIFY(!m_services->preflightChecking());

        // One gate per service's file, so the older request's check can be made to end last.
        auto easterGate = std::make_shared<QSemaphore>();
        auto christmasGate = std::make_shared<QSemaphore>();
        const QString easterFile = pathOf(ids[0]);
        m_services->setMediaDecode([easterGate, christmasGate, easterFile](const QString &path, MediaAsset::Kind) {
            (path == easterFile ? easterGate : christmasGate)->tryAcquire(1, 5000);
            return QString();
        });
        const QString easterChecked = QStringLiteral("Checked the media in \"Easter Sunday\": nothing is missing or damaged.");
        const QString christmasChecked = QStringLiteral("Checked the media in \"Christmas\": nothing is missing or damaged.");

        QVERIFY(m_services->runPreflight(christmas));   // the open one
        QVERIFY(m_services->runPreflight(easter));
        easterGate->release(1);
        QTRY_COMPARE(m_services->report(), easterChecked);
        christmasGate->release(1);
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->report(), easterChecked);

        QVERIFY(m_services->runPreflight(easter));
        QVERIFY(m_services->runPreflight(christmas));
        christmasGate->release(1);
        QTRY_COMPARE(m_services->report(), christmasChecked);
        easterGate->release(1);   // the dropped check's file
        QTest::qWait(100);
        QCOMPARE(m_services->report(), christmasChecked);
    }

    // Deleting an asset the service uses, from the media pane, marks its item at once.
    void deletingAnAssetTheServiceUsesMarksItsItem()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), ids[0], "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightChecking());

        QVERIFY(m_media->removeAsset(ids[0]));
        QTRY_COMPARE(m_services->preflightSummary(), QStringLiteral("1 item has missing or damaged media."));
        const QString warning = item(0).value("mediaWarnings").toString();
        QVERIFY2(warning.contains("no longer in the library"), qPrintable(warning));
    }

    // A disabled slide doesn't go live, so its own background being missing isn't a problem for its
    // item (#533). Show mode lists the slide, but the preflight reports it only once it's enabled.
    void aDisabledSlidesMissingBackgroundIsReportedOnceItsEnabled()
    {
        const QStringList ids = importImages({"Sunrise.png"});
        Song song;
        song.title = QStringLiteral("Grace");
        song.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"g1", "g2"}}};
        song.groups[0].fitSlideOverrides();
        overrides::setSlideEnabled(song.groups[0].slideOverrides[0], false);
        overrides::setBackground(song.groups[0].slideOverrides[0], BackgroundRef::media(QUuid::fromString(ids[0])));
        QVERIFY(m_songs->saveSong(song).ok);
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addSong(song.id.toString(QUuid::WithoutBraces)));
        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(m_services->openService(m_services->openId()));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
        QCOMPARE(item(0).value("mediaWarnings").toString(), QString());

        overrides::setSlideEnabled(song.groups[0].slideOverrides[0], true);
        QVERIFY(m_songs->saveSong(song).ok);
        QTRY_COMPARE(m_services->preflightSummary(), QStringLiteral("1 item has missing or damaged media."));
        const QString warning = item(0).value("mediaWarnings").toString();
        QVERIFY2(warning.contains("Sunrise.png") && warning.contains("missing"), qPrintable(warning));
    }

    // The issue's third test: at show time a missing file never blanks the screen. The
    // background that was up stays, and the operator is told why.
    void takingAMissingMediaItemLiveKeepsTheOldBackgroundAndAlerts()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QVERIFY(m_services->addMedia(service, ids[1], "Cross", -1));
        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_live->backgroundId(), ids[0]);
        QVERIFY(QFile::remove(pathOf(ids[1])));   // gone after the preflight said it was fine

        m_services->goLive(1);
        QCOMPARE(m_live->backgroundId(), ids[0]);
        QVERIFY(!m_live->backgroundCleared());
        QVERIFY2(m_live->backgroundAlert().contains("Cross.png"), qPrintable(m_live->backgroundAlert()));
    }

    // With nothing up, the layer stays empty (black) and the operator is still told.
    void aMissingMediaItemWithNothingUpLeavesTheLayerEmptyAndAlerts()
    {
        const QStringList ids = importImages({"Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), ids[0], "Cross", -1));
        QVERIFY(QFile::remove(pathOf(ids[0])));

        m_services->goLive(0);
        QCOMPARE(m_live->backgroundId(), QString());
        QVERIFY2(m_live->backgroundAlert().contains("Cross.png"), qPrintable(m_live->backgroundAlert()));
    }

    // What the operator sees: a badge on the item saying what's wrong, and the summary.
    void theServiceListShowsTheBadgeAndTheSummary()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QVERIFY(m_services->addMedia(service, ids[1], "Cross", -1));
        QVERIFY(QFile::remove(pathOf(ids[1])));
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(m_services->runPreflight(service));

        QQuickItem *summary = nullptr;
        QTRY_VERIFY((summary = findItem(window->contentItem(), "preflightSummary")) && summary->isVisible());
        QTRY_COMPARE(summary->property("text").toString(), QStringLiteral("1 item has missing or damaged media."));
        // #265: the summary's small text reaches 4.5:1 on the card's tint over the sidebar panel.
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const QColor card = over(summary->property("color").value<QColor>(), theme->property("bgPanel").value<QColor>());
        const QColor text = findItem(summary, "calloutText")->property("color").value<QColor>();
        QVERIFY2(contrastRatio(text, card) >= 4.5, qPrintable(QString::number(contrastRatio(text, card))));
        // The preflight rebuilds the rows, so each use looks up the badge again.
        QTRY_VERIFY(shown(window, "itemWarning1"));
        const QString toolTip = item(window, "itemWarning1")->property("toolTipText").toString();
        QVERIFY2(toolTip.contains("Cross.png"), qPrintable(toolTip));
        QVERIFY(!findItem(window->contentItem(), "itemWarning0")->isVisible());

        // Clicking it selects the item and opens its menu, where relink and remove are.
        auto *menu = window->findChild<QObject *>("itemMenu");
        QVERIFY(menu);
        click(window, "itemWarning1");
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(m_services->selectedIndex(), 1);
        auto *relink = window->findChild<QObject *>("relinkMedia");
        QVERIFY(relink && relink->property("enabled").toBool());
    }

    // The issue's second test: relinking to another asset fixes it, for a media item, a
    // song's background in this service, and the service's default.
    void relinkingFixesIt()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png", "Dove.png", "Default.png"});
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nAmazing grace how sweet the sound\n"));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[1], "Cross", -1));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_services->setItemBackground(service, itemId(1), ids[0]));
        QVERIFY(m_services->setServiceBackground(service, ids[3]));
        for (int i : {0, 1, 3})
            QVERIFY(QFile::remove(pathOf(ids[i])));
        QVERIFY(m_services->openService(m_services->openId()));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY2(m_services->preflightSummary().startsWith("2 items have missing or damaged media."),
                 qPrintable(m_services->preflightSummary()));
        QVERIFY(m_services->preflightSummary().contains("Default.png"));

        QVERIFY(m_services->relinkItem(service, itemId(0), ids[2]));
        QVERIFY(m_services->relinkItem(service, itemId(1), ids[2]));
        QVERIFY(m_services->relinkServiceBackground(service, ids[2]));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
        QCOMPARE(item(0).value("mediaWarnings").toString(), QString());
        QCOMPARE(item(0).value("title").toString(), QStringLiteral("Cross"));   // the operator's name stays
        QCOMPARE(item(1).value("backgroundId").toString(), ids[2]);
        QCOMPARE(m_services->serviceBackgroundId(), ids[2]);
        QVERIFY(m_services->goLive(0));   // and it's what goes live
        QCOMPARE(m_live->backgroundId(), ids[2]);
        QVERIFY(m_live->backgroundAlert().isEmpty());

        QVERIFY(!m_services->relinkItem(service, itemId(0), ""));   // to nothing is removing, not relinking
        QVERIFY(!m_services->relinkServiceBackground(service, ""));
    }

    // Or the broken media is removed: a media item added by hand leaves the service, a background goes so
    // the song's own shows, and the default goes.
    void removingTheMissingMediaClearsIt()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png", "Default.png"});
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nAmazing grace how sweet the sound\n"));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[1], "Cross", -1));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_services->setItemBackground(service, itemId(1), ids[0]));
        QVERIFY(m_services->setServiceBackground(service, ids[2]));
        for (const QString &id : ids)
            QVERIFY(QFile::remove(pathOf(id)));
        QVERIFY(m_services->openService(m_services->openId()));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(!m_services->preflightSummary().isEmpty());

        // Each repair notifies the banner, even when it adds nothing new to verify. The PR #129
        // review asked for this.
        QSignalSpy changed(m_services, &ServiceList::preflightChanged);
        QVERIFY(m_services->removeMissingMedia(service, itemId(1)));
        QCOMPARE(item(1).value("backgroundId").toString(), QString());
        QCOMPARE(item(1).value("mediaWarnings").toString(), QString());
        QVERIFY(!changed.isEmpty());
        changed.clear();
        QVERIFY(m_services->removeMissingMedia(service, itemId(0)));
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(item(0).value("title").toString(), QStringLiteral("Amazing Grace"));
        QVERIFY(!changed.isEmpty());
        // The default's line comes last, so starting with it means no item line is left.
        QVERIFY2(m_services->preflightSummary().startsWith("The service's default background:"),
                 qPrintable(m_services->preflightSummary()));
        QVERIFY(m_services->preflightSummary().contains("Default.png"));
        changed.clear();
        QVERIFY(m_services->removeServiceBackground(service));
        QCOMPARE(m_services->serviceBackgroundId(), QString());
        QCOMPARE(m_services->preflightSummary(), QString());
        QVERIFY(!changed.isEmpty());
    }

    // A plan item keeps its place and its Planning Center link when its missing file is removed (#622).
    void removingAPlanItemsMissingFileKeepsTheItem()
    {
        const QStringList ids = importImages({"Cross.png"});
        ServiceItem welcome;
        welcome.id = QUuid::createUuid();
        welcome.title = "Welcome";
        welcome.pcoItemId = "2";
        welcome.importSnapshot = {{"itemType", "item"}, {"title", "Welcome"}, {"lengthSeconds", 90}};
        Service plan;
        plan.title = "Sunday";
        plan.items = {welcome};
        ServiceStore store(*m_songs->library());
        QVERIFY(store.save(plan).ok);
        const QString service = plan.id.toString(QUuid::WithoutBraces);
        QVERIFY(m_services->openService(service));
        QVERIFY(m_services->fillWithMedia(service, itemId(0), ids[0]));
        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(m_services->openService(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(item(0).value("canRelink").toBool());

        QVERIFY(m_services->removeMissingMedia(service, itemId(0)));
        const Service stored = *store.load(plan.id);
        QCOMPARE(stored.items, plan.items);
        QVERIFY(stored.removedPcoItems.isEmpty());
        QCOMPARE(m_services->preflightSummary(), QString());
    }

    // PR #129 review: a repair that has nothing new to verify (the asset it points at was
    // checked already, or nothing is left to check) still changes the summary, so the banner
    // is told.
    void relinkingToACheckedAssetEmitsPreflightChanged()
    {
        const QStringList ids = importImages({"Cross.png", "Dove.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Cross", -1));
        QVERIFY(m_services->addMedia(service, ids[1], "Dove", -1));
        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(!m_services->preflightSummary().isEmpty());

        QSignalSpy changed(m_services, &ServiceList::preflightChanged);
        QVERIFY(m_services->relinkItem(service, itemId(0), ids[1]));
        QVERIFY(!changed.isEmpty());
        QCOMPARE(m_services->preflightSummary(), QString());
    }

    // PR #129 review: the picker answers after the item is gone (an import finished and opened
    // another service), and that must not reach the service's default, or any other item.
    void aRepairToAnItemThatIsGoneFailsWithAReportAndChangesNothing()
    {
        const QStringList ids = importImages({"Cross.png", "Dove.png", "Default.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Cross", -1));
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nAmazing grace how sweet the sound\n"));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_services->setServiceBackground(service, ids[2]));
        const QString gone = itemId(0);
        QVERIFY(m_services->removeItem(service, gone));

        QVERIFY(!m_services->relinkItem(service, gone, ids[1]));
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
        QCOMPARE(m_services->serviceBackgroundId(), ids[2]);

        QVERIFY(!m_services->removeMissingMedia(service, gone));
        QCOMPARE(m_services->serviceBackgroundId(), ids[2]);
        QCOMPARE(m_services->items().size(), 1);

        QVERIFY(!m_services->setItemBackground(service, gone, ids[1]));
        QCOMPARE(m_services->serviceBackgroundId(), ids[2]);
        QCOMPARE(item(0).value("backgroundId").toString(), QString());
    }

    // The picker was opened in one service, and a different service is open when the choice
    // arrives. The item repair is refused. The default background still changes on the
    // service the picker was opened in (#466).
    void aRepairChosenInAnotherServiceIsRefused()
    {
        const QStringList ids = importImages({"Cross.png", "Dove.png", "Default.png"});
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nAmazing grace how sweet the sound\n"));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Cross", -1));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        const QString cross = itemId(0);
        const QString song = itemId(1);
        QVERIFY(QFile::remove(pathOf(ids[0])));

        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_services->setServiceBackground(christmas, ids[2]));
        QVERIFY(m_services->addMedia(christmas, ids[0], "Cross", -1));
        QVERIFY(christmas != easter);
        QTRY_VERIFY(!m_services->preflightChecking());

        QVERIFY(m_services->relinkServiceBackground(easter, ids[1]));
        ServiceStore store(*m_songs->library());
        QCOMPARE(store.load(QUuid::fromString(easter))->defaultBackground.mediaAsset(), QUuid::fromString(ids[1]));
        QVERIFY(m_services->removeServiceBackground(easter));
        QVERIFY(store.load(QUuid::fromString(easter))->defaultBackground.isNull());
        QVERIFY(!m_services->relinkItem(easter, cross, ids[1]));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->removeMissingMedia(easter, cross));
        QVERIFY(!m_services->setItemBackground(easter, song, ids[1]));
        QCOMPARE(m_services->serviceBackgroundId(), ids[2]);
        QCOMPARE(m_services->items().size(), 2);
        QCOMPARE(item(0).value("backgroundId").toString(), QString());

        // Back in the service it was chosen in, the same choice works.
        QVERIFY(m_services->openService(easter));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(m_services->relinkItem(easter, cross, ids[1]));
        QVERIFY(m_services->setItemBackground(easter, song, ids[1]));
        QCOMPARE(item(1).value("backgroundId").toString(), ids[1]);
    }

    // Check media on a service that isn't open writes its result to the report and leaves
    // the open service's check and badges unchanged (#466).
    void checkingAServiceThatIsntOpenReportsWhatItFound()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Sunrise", -1));
        QVERIFY(m_services->addMedia(easter, ids[1], "Cross", -1));
        QVERIFY(m_services->createService("Advent"));
        const QString advent = m_services->openId();
        QVERIFY(m_services->addMedia(advent, ids[0], "Sunrise", -1));
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addMedia(christmas, ids[0], "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(QFile::remove(pathOf(ids[1])));
        QTRY_VERIFY(!m_services->preflightChecking());

        QVERIFY(m_services->runPreflight(easter));
        QTRY_COMPARE(m_services->report(),
                     QStringLiteral("Checked the media in \"Easter Sunday\": 1 item has missing or damaged media."));
        QVERIFY(m_services->runPreflight(advent));
        QTRY_COMPARE(m_services->report(), QStringLiteral("Checked the media in \"Advent\": nothing is missing or damaged."));

        QCOMPARE(m_services->openId(), christmas);
        QCOMPARE(m_services->preflightSummary(), QString());
        QCOMPARE(item(0).value("mediaWarnings").toString(), QString());
    }

    // #130 review: a preflight update while itemMenu is up refreshes the menu's snapshot
    // for the same item id, so Relink / Remove missing media track the current canRelink.
    void preflightUpdateRefreshesOpenMenuForSameItem()
    {
        const QStringList ids = importImages({"Cross.png"});
        const QString crossPath = pathOf(ids[0]);
        QFile orig(crossPath);
        QVERIFY(orig.open(QIODevice::ReadOnly));
        const QByteArray crossBytes = orig.readAll();
        orig.close();

        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Cross", -1));
        QVERIFY(QFile::remove(crossPath));
        QVERIFY(m_services->openService(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(item(0).value("canRelink").toBool());

        QQuickWindow *window = loadOperatorWindow();
        auto *menu = window->findChild<QObject *>("itemMenu");
        auto *relink = window->findChild<QObject *>("relinkMedia");
        auto *removeMissing = window->findChild<QObject *>("removeMissingMedia");
        QVERIFY(menu && relink && removeMissing);

        m_services->select(0);
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(relink->property("enabled").toBool());
        QVERIFY(removeMissing->property("enabled").toBool());

        // Restore the missing file and re-run preflight while the menu stays open.
        QFile restored(crossPath);
        QVERIFY(restored.open(QIODevice::WriteOnly));
        QCOMPARE(restored.write(crossBytes), crossBytes.size());
        restored.close();
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(!m_services->preflightChecking());

        QVERIFY(menu->property("visible").toBool());
        QTRY_VERIFY(!relink->property("enabled").toBool());
        QTRY_VERIFY(!removeMissing->property("enabled").toBool());

        // And when the file disappears again while the menu is open, they re-enable.
        QVERIFY(QFile::remove(crossPath));
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(!m_services->preflightChecking());

        QVERIFY(menu->property("visible").toBool());
        QTRY_VERIFY(relink->property("enabled").toBool());
        QTRY_VERIFY(removeMissing->property("enabled").toBool());
    }

    // Smoke test for the item menu's repairs. Relink media… opens the picker and passes the
    // choice to relinkItem. Remove missing media calls removeMissingMedia. After both run, no
    // media is missing and the banner hides.
    void theItemMenuRepairsReachServiceList()
    {
        const QStringList ids = importImages({"Cross.png", "Sunrise.png", "Dove.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Cross", -1));
        QVERIFY(m_services->addMedia(service, ids[1], "Sunrise", -1));
        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(QFile::remove(pathOf(ids[1])));
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(m_services->runPreflight(service));
        QQuickItem *summary = nullptr;
        QTRY_VERIFY((summary = findItem(window->contentItem(), "preflightSummary")) && summary->isVisible());
        QTRY_VERIFY(!m_services->preflightChecking());

        auto *menu = window->findChild<QObject *>("itemMenu");
        auto *relink = window->findChild<QObject *>("relinkMedia");
        auto *removeMissing = window->findChild<QObject *>("removeMissingMedia");
        auto *picker = window->findChild<QObject *>("serviceBackgroundPicker");
        QVERIFY(menu && relink && removeMissing && picker);
        auto openMenuOn = [&](int index) {
            m_services->select(index);
            return QMetaObject::invokeMethod(menu, "open");
        };

        QVERIFY(openMenuOn(0));
        QTRY_VERIFY(menu->property("visible").toBool());
        QTRY_VERIFY(relink->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(relink, "triggered"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, ids[2])));
        ServiceStore store(*m_songs->library());
        QCOMPARE(store.load(QUuid::fromString(service))->items[0].ref, QUuid::fromString(ids[2]));
        QTRY_VERIFY(!m_services->preflightChecking());

        QVERIFY(openMenuOn(1));
        QTRY_VERIFY(menu->property("visible").toBool());
        QTRY_VERIFY(removeMissing->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(removeMissing, "triggered"));
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(item(0).value("title").toString(), QStringLiteral("Cross"));
        QTRY_VERIFY(!summary->isVisible());
    }

    // #130 review: the menu flag is not the authorization. relinkItem and removeMissingMedia
    // refuse with a report when the item's own media is no longer missing, and follow the
    // item by id after another program reorders the service on disk.
    void repairsRefuseWhenItemMediaIsNoLongerMissing()
    {
        const QStringList ids = importImages({"Cross.png", "Sunrise.png", "Dove.png"});
        auto readBytes = [](const QString &path) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly))
                qFatal("couldn't read test media");
            return f.readAll();
        };
        auto writeBytes = [](const QString &path, const QByteArray &bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        const QString crossPath = pathOf(ids[0]);
        const QString sunrisePath = pathOf(ids[1]);
        const QByteArray crossBytes = readBytes(crossPath);
        const QByteArray sunriseBytes = readBytes(sunrisePath);

        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nAmazing grace how sweet the sound\n"));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Cross", -1));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        const QString crossId = itemId(0);
        const QString songId = itemId(1);
        QVERIFY(m_services->setItemBackground(service, songId, ids[1]));

        // Missing first, then restored before stale repair calls land.
        QVERIFY(QFile::remove(crossPath));
        QVERIFY(QFile::remove(sunrisePath));
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(item(0).value("canRelink").toBool());
        QVERIFY(item(1).value("canRelink").toBool());

        QVERIFY(writeBytes(crossPath, crossBytes));
        QVERIFY(writeBytes(sunrisePath, sunriseBytes));
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(!item(0).value("canRelink").toBool());
        QVERIFY(!item(1).value("canRelink").toBool());

        // Stale Remove missing media / Relink must not delete Cross or clear the song background.
        QVERIFY(refused([&] { return m_services->removeMissingMedia(service, crossId); }, "no missing media"));
        QVERIFY(refused([&] { return m_services->relinkItem(service, crossId, ids[2]); }, "no missing media"));
        QVERIFY(refused([&] { return m_services->removeMissingMedia(service, songId); }, "no missing media"));
        QVERIFY(refused([&] { return m_services->relinkItem(service, songId, ids[2]); }, "no missing media"));
        QCOMPARE(m_services->items().size(), 2);
        ServiceStore store(*m_songs->library());
        {
            const Service stored = *store.load(QUuid::fromString(service));
            QCOMPARE(stored.items[0].ref, QUuid::fromString(ids[0]));
            QCOMPARE(item(1).value("backgroundId").toString(), ids[1]);
        }

        // When missing again, relinkItem and removeMissingMedia still land on the right item
        // by id even after another program reorders the service on disk.
        QVERIFY(QFile::remove(crossPath));
        QVERIFY(QFile::remove(sunrisePath));
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(item(0).value("canRelink").toBool());
        QVERIFY(item(1).value("canRelink").toBool());

        auto reverseOnDisk = [&] {
            Service s = *store.load(QUuid::fromString(service));
            std::reverse(s.items.begin(), s.items.end());
            QVERIFY(store.save(s).ok);
        };
        reverseOnDisk();
        QVERIFY(m_services->relinkItem(service, crossId, ids[2]));
        QCOMPARE(store.load(QUuid::fromString(service))->items[1].id, QUuid::fromString(crossId));
        QCOMPARE(store.load(QUuid::fromString(service))->items[1].ref, QUuid::fromString(ids[2]));

        reverseOnDisk();
        QVERIFY(m_services->removeMissingMedia(service, songId));
        const Service after = *store.load(QUuid::fromString(service));
        QCOMPARE(after.items.size(), 2);
        QCOMPARE(after.items[1].id, QUuid::fromString(songId));
        QCOMPARE(item(1).value("backgroundId").toString(), QString());
    }

    // Covers #130 round 3. After the preflight flags an item, another program repairs the item's
    // media reference or background on disk. removeMissingMedia and relinkItem both compare the
    // stored item, under the lock, with what the preflight flagged. On a mismatch they refuse
    // with a report and leave the repaired item untouched.
    void repairsRefuseWhenAnotherProgramRepairedItemOnDisk()
    {
        const QStringList ids = importImages({"Cross.png", "Sunrise.png", "Dove.png", "Other.png"});
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nAmazing grace how sweet the sound\n"));
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Cross", -1));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        const QString crossId = itemId(0);
        const QString songId = itemId(1);
        QVERIFY(m_services->setItemBackground(service, songId, ids[1]));

        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(QFile::remove(pathOf(ids[1])));
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(item(0).value("canRelink").toBool());
        QVERIFY(item(1).value("canRelink").toBool());

        ServiceStore store(*m_songs->library());
        const QUuid serviceUuid = QUuid::fromString(service);
        const QUuid doveUuid = QUuid::fromString(ids[2]);

        // 1. Another program repairs the media item's reference on disk to point at Dove.
        {
            Service onDisk = *store.load(serviceUuid);
            onDisk.items[0].ref = doveUuid;
            QVERIFY(store.save(onDisk).ok);
        }
        QVERIFY(refused([&] { return m_services->removeMissingMedia(service, crossId); }, "Nothing was changed"));
        QVERIFY(refused([&] { return m_services->relinkItem(service, crossId, ids[3]); }, "Nothing was changed"));
        {
            const Service stored = *store.load(serviceUuid);
            QCOMPARE(stored.items.size(), 2);
            QCOMPARE(stored.items[0].id, QUuid::fromString(crossId));
            QCOMPARE(stored.items[0].ref, doveUuid);
        }

        // 2. Another program repairs the song item's background on disk to point at Dove.
        {
            Service onDisk = *store.load(serviceUuid);
            overrides::setBackground(onDisk.items[1].overrides, BackgroundRef::media(doveUuid));
            QVERIFY(store.save(onDisk).ok);
        }
        QVERIFY(refused([&] { return m_services->removeMissingMedia(service, songId); }, "Nothing was changed"));
        QVERIFY(refused([&] { return m_services->relinkItem(service, songId, ids[3]); }, "Nothing was changed"));
        {
            const Service stored = *store.load(serviceUuid);
            QCOMPARE(stored.items.size(), 2);
            QCOMPARE(stored.items[1].id, QUuid::fromString(songId));
            QCOMPARE(overrideBackground(stored.items[1].overrides).mediaAsset(), doveUuid);
        }

        // 3. Another program clears the song's broken background on disk: both repairs still refuse.
        {
            Service onDisk = *store.load(serviceUuid);
            overrides::setBackground(onDisk.items[1].overrides, {});
            QVERIFY(store.save(onDisk).ok);
        }
        QVERIFY(refused([&] { return m_services->removeMissingMedia(service, songId); }, "Nothing was changed"));
        QVERIFY(refused([&] { return m_services->relinkItem(service, songId, ids[3]); }, "Nothing was changed"));
        QVERIFY(overrideBackground(store.load(serviceUuid)->items[1].overrides).mediaAsset().isNull());

        // 4. Another program changes the Media item's kind to Text carrying the same broken asset
        // as its background: the flagged media target no longer matches, so both repairs refuse.
        {
            Service onDisk = *store.load(serviceUuid);
            onDisk.items[0].kind = ServiceItem::Kind::Text;
            onDisk.items[0].ref = QUuid();
            onDisk.items[0].body = QStringLiteral("Keep me");
            overrides::setBackground(onDisk.items[0].overrides, BackgroundRef::media(QUuid::fromString(ids[0])));
            QVERIFY(store.save(onDisk).ok);
        }
        QVERIFY(refused([&] { return m_services->removeMissingMedia(service, crossId); }, "Nothing was changed"));
        QVERIFY(refused([&] { return m_services->relinkItem(service, crossId, ids[3]); }, "Nothing was changed"));
        {
            const Service stored = *store.load(serviceUuid);
            QCOMPARE(stored.items.size(), 2);
            QCOMPARE(stored.items[0].kind, ServiceItem::Kind::Text);
            QCOMPARE(stored.items[0].body, QStringLiteral("Keep me"));
            QCOMPARE(overrideBackground(stored.items[0].overrides).mediaAsset(), QUuid::fromString(ids[0]));
        }
    }

    // The issue's last test: verifying runs on a worker, so the window keeps going while a
    // big service's files are hashed and decoded.
    void thePreflightDoesntHoldUpTheWindowOnALargeService()
    {
        const QStringList ids = importImages({"A.png", "B.png", "C.png"});
        QVERIFY(m_services->createService("Big Sunday"));
        const QString service = m_services->openId();
        for (int i = 0; i < 150; ++i)
            QVERIFY(m_services->addMedia(service, ids[i % ids.size()], QStringLiteral("Item %1").arg(i), -1));
        QTRY_VERIFY(!m_services->preflightChecking());

        // Each decode waits to be let go (5 s at most, so a decode on this thread fails the
        // time check rather than hanging the test).
        auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) {
            gate->tryAcquire(1, 5000);
            return QString();
        });
        QElapsedTimer opening;
        opening.start();
        QVERIFY(m_services->openService(m_services->openId()));
        QVERIFY2(opening.elapsed() < 2000, qPrintable(QString::number(opening.elapsed())));
        QVERIFY(m_services->preflightChecking());
        bool ticked = false;
        QTimer::singleShot(0, this, [&] { ticked = true; });
        QTRY_VERIFY(ticked);   // the event loop runs while the worker waits
        QVERIFY(m_services->preflightChecking());

        gate->release(int(ids.size()));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
    }

    // An import saves a file about every 100 ms and the library says so each time. The
    // preflight waits for it to go quiet instead of starting over each time.
    // The preflight runs on a low-priority thread. On a loaded Mac one run took 5.9 s, so each wait
    // here gets 20 s, as the backup and restore waits do.
    void aBurstOfLibraryChangesIsOneRun()
    {
        const QStringList ids = importImages({"Sunrise.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightChecking());

        QSignalSpy changes(m_services, &ServiceList::preflightChanged);
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        const qsizetype oneRun = changes.size();
        QVERIFY(oneRun > 0);

        changes.clear();
        for (int i = 0; i < 5; ++i)
            emit m_media->snapshotChanged();
        QVERIFY(m_services->preflightChecking());   // one is on its way
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(changes.size(), oneRun + 1);       // the notice that it's coming, then one run
    }

    // The service is gone, so is its check.
    void deletingTheOpenServiceStopsItsCheck()
    {
        const QStringList ids = importImages({"Sunrise.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), ids[0], "Sunrise", -1));
        QTRY_VERIFY(!m_services->preflightChecking());

        auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) {
            gate->tryAcquire(1, 5000);
            return QString();
        });
        QVERIFY(m_services->openService(m_services->openId()));
        QVERIFY(m_services->preflightChecking());

        QVERIFY(m_services->removeService(m_services->openId()));
        QVERIFY(!m_services->preflightChecking());
        QCOMPARE(m_services->preflightSummary(), QString());
        gate->release(1);
    }

    // Deleting a service from its row while Check media is checking it cancels the check (#466).
    void deletingAServiceBeingCheckedDropsItsCheck()
    {
        const QStringList ids = importImages({"Sunrise.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Sunrise", -1));
        QVERIFY(m_services->createService("Christmas"));
        QTRY_VERIFY(!m_services->preflightChecking());

        auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) {
            gate->tryAcquire(1, 5000);
            return QString();
        });
        QVERIFY(m_services->runPreflight(easter));
        QCOMPARE(m_services->report(), QStringLiteral("Checking the media in \"Easter Sunday\"…"));
        QVERIFY(m_services->removeService(easter));
        QCOMPARE(m_services->report(), QString());
        gate->release(1);
        QTest::qWait(100);
        QCOMPARE(m_services->report(), QString());
    }

    // The check that deleting its service cancels leaves a message set since it started, for the open
    // service and for one that isn't open (#619).
    void aCancelledCheckKeepsANewerMessage_data()
    {
        QTest::addColumn<bool>("open");
        QTest::newRow("open service") << true;
        QTest::newRow("another service") << false;
    }
    void aCancelledCheckKeepsANewerMessage()
    {
        QFETCH(bool, open);
        const QStringList ids = importImages({"Sunrise.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, ids[0], "Sunrise", -1));
        QVERIFY(open || m_services->createService("Christmas"));
        QTRY_VERIFY(!m_services->preflightChecking());

        auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) {
            gate->tryAcquire(1, 5000);
            return QString();
        });
        QVERIFY(m_services->runPreflight(easter));
        m_services->reportUnsavedReference("John 3:16");
        const QString newer = m_services->report();
        QVERIFY(m_services->removeService(easter));
        QCOMPARE(m_services->report(), newer);
        gate->release(1);
    }

    // #420: a tile draws its file as the output does, so it needs the file's scaling and kind. A text
    // slide's background needs them too. The open grid rereads its slides when a file's scaling changes.
    void tilesFollowTheirFilesScaling()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png", "Dove.png", "Dawn.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QVERIFY(m_services->addText(service, "Welcome", "Welcome to Easter Sunday"));
        QVERIFY(m_services->setItemBackground(service, itemId(1), ids[1]));
        QVERIFY(m_services->addText(service, "Offering", "Offering"));
        QVERIFY(m_services->setServiceBackground(service, ids[3]));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(drawnAsset(0).value("scaling").toString(), QStringLiteral("default"));
        QCOMPARE(drawnAsset(1).value("scaling").toString(), QStringLiteral("default"));
        QCOMPARE(drawnAsset(1).value("kind").toString(), QStringLiteral("image"));

        // No tile draws a file that isn't in the service, or one that's only its default background.
        QSignalSpy changed(m_services, &ServiceList::serviceChanged);
        QVERIFY(m_media->setScaling(ids[2], "fit"));
        QVERIFY(m_media->setScaling(ids[3], "fit"));
        QCOMPARE(changed.count(), 0);

        QVERIFY(m_media->setScaling(ids[1], "fit"));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(drawnAsset(0).value("scaling").toString(), QStringLiteral("default"));
        QCOMPARE(drawnAsset(1).value("scaling").toString(), QStringLiteral("fit"));

        // A color has no file.
        QVERIFY(m_services->setItemBackground(service, itemId(1), "#336699"));
        QCOMPARE(drawnAsset(1).value("scaling").toString(), QString());
        QCOMPARE(drawnAsset(1).value("kind").toString(), QString());
    }

    // Show mode's tiles (#407) draw a media item's background from its thumbnail. A text slide's
    // tile draws the background set on its item, but not the service's default (#513). Once the
    // preflight finds that a background's file is missing, the tile shows the file as missing.
    void tilesShowEachSlidesBackgroundAndMarkMissingMedia()
    {
        const QStringList ids = importImages({"Sunrise.png", "Cross.png", "Dove.png"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addMedia(service, ids[0], "Sunrise", -1));
        QVERIFY(m_services->addText(service, "Welcome", "Welcome to Easter Sunday"));
        QVERIFY(m_services->setServiceBackground(service, ids[1]));
        QTRY_VERIFY(!m_services->preflightChecking());

        const QVariantMap media = m_services->slidesFor(0).value(0).toMap();
        QVERIFY(media.value("media").toBool());
        QCOMPARE(background(0).value("id").toString(), ids[0]);
        QCOMPARE(drawnAsset(0).value("thumbnail").toUrl(), m_media->asset(ids[0]).value("thumbnail").toUrl());
        QVERIFY(!drawnAsset(0).value("thumbnail").toUrl().isEmpty());
        QCOMPARE(background(0).value("trouble").toString(), QString());
        QCOMPARE(background(0).value("kind").toString(), QStringLiteral("image"));
        QVERIFY(!m_services->slidesFor(1).value(0).toMap().value("media").toBool());
        QCOMPARE(background(1).value("id").toString(), QString());
        QCOMPARE(drawnAsset(1).value("thumbnail").toUrl(), QUrl());

        // The grid rereads the slides on serviceChanged.
        QSignalSpy changed(m_services, &ServiceList::serviceChanged);
        QVERIFY(QFile::remove(pathOf(ids[0])));
        QVERIFY(m_services->runPreflight(service));
        QTRY_COMPARE(background(0).value("trouble").toString(), QStringLiteral("Missing"));
        QVERIFY(changed.count() > 0);

        // The text slide's tile draws no default background, so it shows no trouble.
        changed.clear();
        QVERIFY(QFile::remove(pathOf(ids[1])));
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(changed.count() > 0);
        QCOMPARE(background(1).value("trouble").toString(), QString());

        // A background set on the text item shows on its tile, and is marked when it's missing.
        const QString text = itemId(1);
        QVERIFY(m_services->setItemBackground(service, text, ids[2]));
        QCOMPARE(background(1).value("id").toString(), ids[2]);
        QCOMPARE(drawnAsset(1).value("thumbnail").toUrl(), m_media->asset(ids[2]).value("thumbnail").toUrl());
        QCOMPARE(background(1).value("trouble").toString(), QString());
        QVERIFY(m_services->setItemBackground(service, text, ids[1]));
        QTRY_COMPARE(background(1).value("trouble").toString(), QStringLiteral("Missing"));
        // A color (#399) has no still and no file that could be missing, so the tile draws the color.
        QVERIFY(m_services->setItemBackground(service, text, "#336699"));
        QCOMPARE(background(1).value("color").toString(), QStringLiteral("#336699"));
        QCOMPARE(drawnAsset(1).value("thumbnail").toUrl(), QUrl());
        QCOMPARE(background(1).value("trouble").toString(), QString());
        QVERIFY(m_services->setItemBackground(service, text, QString()));
        QCOMPARE(background(1).value("id").toString(), QString());
        QCOMPARE(background(1).value("color").toString(), QString());
        QCOMPARE(drawnAsset(1).value("thumbnail").toUrl(), QUrl());

        // A deleted asset's thumbnail goes with it; the tile no longer knows its kind.
        QVERIFY(!drawnAsset(0).value("thumbnail").toUrl().isEmpty());
        QVERIFY(m_media->removeAsset(ids[0]));
        QTRY_COMPARE(drawnAsset(0).value("thumbnail").toUrl(), QUrl());
        QCOMPARE(background(0).value("kind").toString(), QString());
    }

private:
    // Opens a service with one file that is still in iCloud, runs Check media on it, and returns the file's id.
    QString checkOneLateFile(const std::shared_ptr<FakeCloud> &cloud)
    {
        const QString id = importImages({"Sunrise.png"})[0];
        cloud->remove({pathOf(id)});
        if (!m_services->createService("Easter Sunday")
            || !m_services->addMedia(m_services->openId(), id, "Sunrise", -1)
            || !m_services->runPreflight(m_services->openId())
            || !QTest::qWaitFor([this] { return m_services->report().contains("\"Sunrise.png\" is still in iCloud."); }))
            qFatal("no late file");
        return id;
    }

    // Makes the media download and the checks use a fake iCloud. No run starts by itself.
    MediaDownload *useCloud(const std::shared_ptr<FakeCloud> &cloud)
    {
        auto *download = m_engine->singletonInstance<MediaDownload *>("Visualis.Ui", "MediaDownload");
        if (!download)
            qFatal("no media download");
        const MediaDownload::FileAccess access = cloud->access(cloud);
        download->setFileAccess(access);
        download->setTiming({.afterOpening = std::chrono::hours(1), .afterRun = std::chrono::hours(1),
                             .afterFailure = std::chrono::hours(1), .look = std::chrono::milliseconds(20)});
        m_services->setNeedsDownload(access.needsDownload);
        return download;
    }

    // Returns true if the repair was refused with exactly one report that contains `text`.
    // Otherwise, logs what happened.
    bool refused(const std::function<bool()> &repair, const QString &text)
    {
        QSignalSpy reported(m_services, &ServiceList::reportChanged);
        const bool done = repair();
        if (!done && reported.count() == 1 && m_services->report().contains(text))
            return true;
        qWarning() << "done:" << done << "reports:" << reported.count() << "report:" << m_services->report();
        return false;
    }

    // Imports solid-colour images by these names; their asset ids, in the same order.
    QStringList importImages(const QStringList &names)
    {
        QTemporaryDir in;
        for (int i = 0; i < names.size(); ++i) {
            QImage image(64, 36, QImage::Format_RGB32);
            image.fill(QColor::fromHsv(i * 40 % 360, 200, 200));
            if (!image.save(in.filePath(names[i])))
                qFatal("couldn't write a test image");
        }
        QSignalSpy finished(m_media, &MediaLibrary::importFinished);
        if (!m_media->importFiles({QUrl::fromLocalFile(in.path())}) || !finished.wait(10'000))
            qFatal("the import didn't finish");
        QStringList ids;
        for (const QString &name : names) {
            for (const QVariant &a : m_media->assets()) {
                if (a.toMap().value("name").toString() == name)
                    ids << a.toMap().value("id").toString();
            }
        }
        if (ids.size() != names.size())
            qFatal("an image wasn't imported");
        return ids;
    }

    QString hashOf(const QString &id) const
    {
        return m_media->snapshot().assets.value(QUuid::fromString(id)).contentHash;
    }
    QString pathOf(const QString &id) const { return checkMedia(m_media->snapshot(), QUuid::fromString(id)).path; }
    using OperatorHarness::item;   // beside item(int) below
    QVariantMap item(int index) const { return m_services->items().value(index).toMap(); }
    QString itemId(int index) const { return item(index).value("id").toString(); }
    // The background of the first slide in item `index`, as the slide's tile draws it.
    QVariantMap background(int index) const
    {
        return m_services->slidesFor(index).value(0).toMap().value("background").toMap();
    }
    // What the tile draws of the background's file: {thumbnail, scaling, kind}.
    QVariantMap drawnAsset(int item) const { return background(item).value("asset").toMap(); }

    MediaLibrary *m_media = nullptr;
};

QTEST_MAIN(ServicePreflightTest)
#include "tst_servicepreflight.moc"
