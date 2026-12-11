#include "library/templatelibrary.h"
#include "output/previewlayout.h"
#include "output/stagelayout.h"
#include "library/library.h"
#include "template/template.h"

#include <QElapsedTimer>
#include <QSqlQuery>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "operatorharness.h"
#include "otherprogram.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

QStringList ids(const QVariantList &list, const char *key = "id")
{
    QStringList out;
    for (const QVariant &v : list)
        out << v.toMap().value(key).toString();
    return out;
}

} // namespace

// #162: the right rail's live preview shows the audience output or any stage template.
class PreviewPickerTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }

    void init() { QVERIFY(initHarness()); }

    void cleanup() { m_engine.reset(); }

    void theDefaultIsTheAudienceThenEachStageTemplate()
    {
        QVERIFY(preview()->shownId().isEmpty());
        QVERIFY(preview()->regions().isEmpty());
        QCOMPARE(ids(preview()->options(), "name"), (QStringList{"Audience", "Default"}));

        QSignalSpy optionsChanged(preview(), &PreviewLayout::optionsChanged);
        const QString band = saveStageTemplate("Band");
        QCOMPARE(optionsChanged.count(), 1);
        QCOMPARE(ids(preview()->options(), "name"), (QStringList{"Audience", "Default", "Band"}));
        const QString defaultId = builtInStageTemplate().id.toString(QUuid::WithoutBraces);
        QCOMPARE(ids(preview()->options()), (QStringList{"", defaultId, band}));
    }

    void pickingAStageTemplateShowsItsRegions()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        QCOMPARE(preview()->shownId(), band);
        QCOMPARE(ids(preview()->regions()), (QStringList{"now", "big"}));
    }

    void theChoiceSurvivesARestart()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        restart();
        QCOMPARE(preview()->shownId(), band);
        QCOMPARE(ids(preview()->regions()), (QStringList{"now", "big"}));

        preview()->choose("");
        restart();
        QVERIFY(preview()->shownId().isEmpty());
    }

    // As at startup, where the window (and so PreviewLayout) exists before the library opens.
    void eachLibraryKeepsItsOwnChoice()
    {
        const QString first = m_dir.filePath(QString::number(m_libraries));
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        const QString second = m_dir.filePath(QString::number(++m_libraries));
        QVERIFY(m_songs->openLibrary(second));
        QVERIFY(preview()->shownId().isEmpty());
        const QString pastor = saveStageTemplate("Pastor");
        preview()->choose(pastor);

        QVERIFY(m_songs->openLibrary(first));
        QCOMPARE(preview()->shownId(), band);
        QCOMPARE(ids(preview()->regions()), (QStringList{"now", "big"}));
        QVERIFY(m_songs->openLibrary(second));
        QCOMPARE(preview()->shownId(), pastor);
    }

    // Every template save reloads the library's templates; only a change to what's shown redraws.
    void onlyAChangeToTheShownTemplateRedraws()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        QSignalSpy changed(preview(), &PreviewLayout::changed);

        Template lyrics = builtInLyricsTemplate();
        lyrics.id = QUuid::createUuid();
        lyrics.name = "Lyrics";
        QVERIFY(templates()->save(lyrics).ok);
        preview()->choose(band);
        QCOMPARE(changed.count(), 0);

        Template edited = templates()->templates().value(QUuid::fromString(band));
        edited.regions[0].style.frame = QRectF(0, 0, 1, 0.5);
        QVERIFY(templates()->save(edited).ok);
        QCOMPARE(changed.count(), 1);
    }

    void deletingTheChosenTemplateShowsTheAudience()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        QSignalSpy changed(preview(), &PreviewLayout::changed);
        QVERIFY(templates()->remove(QUuid::fromString(band)).ok);
        QVERIFY(changed.count() > 0);
        QVERIFY(preview()->shownId().isEmpty());
        QVERIFY(preview()->regions().isEmpty());
    }

    // GUI writes don't wait on another program's lock (#133): the pick shows at once, and the
    // save is tried again until the lock is released.
    void aBusyLibraryDoesntHoldUpThePick()
    {
        const QString band = saveStageTemplate("Band");
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(QSqlQuery(other.database()).exec("BEGIN IMMEDIATE"));
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.preview"));
            QElapsedTimer t;
            t.start();
            preview()->choose(band);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(preview()->shownId(), band);
            QVERIFY(QSqlQuery(other.database()).exec("ROLLBACK"));
        }
        QTRY_COMPARE(m_songs->library()->setting("operator.preview"), band);
        restart();
        QCOMPARE(preview()->shownId(), band);
    }

    // Quitting before a retry saves the pick at quit.
    void aPickStillWaitingIsSavedAtQuit()
    {
        const QString band = saveStageTemplate("Band");
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(QSqlQuery(other.database()).exec("BEGIN IMMEDIATE"));
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.preview"));
            preview()->choose(band);
            QVERIFY(QSqlQuery(other.database()).exec("ROLLBACK"));
        }
        preview()->finish();   // at aboutToQuit, before any retry has run
        restart();
        QCOMPARE(preview()->shownId(), band);
    }

    // A save still waiting when another library opens is dropped and logged, not made there.
    void aPendingSaveStaysWithItsLibrary()
    {
        const QString first = m_dir.filePath(QString::number(m_libraries));
        const QString band = saveStageTemplate("Band");
        OtherProgram other(first);
        QVERIFY(QSqlQuery(other.database()).exec("BEGIN IMMEDIATE"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.preview"));
        preview()->choose(band);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("preview's choice wasn't saved"));
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QVERIFY(QSqlQuery(other.database()).exec("ROLLBACK"));
        QTest::qWait(600);   // longer than a retry: nothing may be saved here
        QVERIFY(m_songs->library()->setting("operator.preview").isEmpty());
        QVERIFY(m_songs->openLibrary(first));
        QVERIFY(preview()->shownId().isEmpty());
    }

    void aChoiceThatCantBeDrawnShowsTheAudience()
    {
        const QString lyrics = builtInLyricsTemplate().id.toString(QUuid::WithoutBraces);
        for (const QString &id : {QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("not an id"), lyrics}) {
            preview()->choose(saveStageTemplate("Band"));
            preview()->choose(id);
            QVERIFY2(preview()->shownId().isEmpty(), qPrintable(id));
            QVERIFY(preview()->regions().isEmpty());
        }
    }

    // The rail draws the pick through StageView, the stage output's own component, from what's
    // live; picking changes nothing live, nor the stage output's template.
    void theRailDrawsThePickedTemplateFromWhatIsLive()
    {
        const QString band = saveStageTemplate("Band");
        QQuickWindow *window = liveOperatorWindow();
        QTRY_VERIFY(m_live->hasSlide());
        const QString itemBefore = m_live->itemIdString();
        const QString stageBefore = stageLayout()->templateId();
        QQuickItem *audience = item(window, "audiencePreview");
        QQuickItem *stage = item(window, "stagePreviewLoader");
        QVERIFY(audience->isVisible());
        QVERIFY(!stage->property("active").toBool());

        pick(window, "Band");
        QCOMPARE(preview()->shownId(), band);
        QTRY_VERIFY(stage->isVisible());
        QVERIFY(!audience->isVisible());
        QQuickItem *now = nullptr;
        QTRY_VERIFY((now = findItem(stage, "stageText_now")));
        QCOMPARE(now->property("text").toString(), QStringLiteral("Amazing grace how sweet the sound\nThat saved a wretch like me"));
        QVERIFY(!findItem(stage, "stageText_current"));   // Default's regions aren't drawn

        QCOMPARE(m_live->itemIdString(), itemBefore);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(stageLayout()->templateId(), stageBefore);

        // The keys still drive the slides, and the preview follows.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTRY_COMPARE(now->property("text").toString(), QStringLiteral("I once was lost but now am found\nWas blind but now I see"));
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(m_live->slideIndex(), 0);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);

        pick(window, "Audience");
        QVERIFY(preview()->shownId().isEmpty());
        QTRY_VERIFY(audience->isVisible());
        QTRY_VERIFY(!stage->property("active").toBool());
    }

    // While the popup of a combo box on screen in Show is open, Main ignores the output keys, and
    // the Esc that closes the popup doesn't clear the screen (#449). This picker is one such combo
    // box. The test finds the combo boxes instead of listing them, so it also checks a new one.
    void everyShowComboBoxHoldsTheKeys()
    {
        QQuickWindow *window = liveOperatorWindow();   // a 3-slide song live at slide 0
        click(window, "libraryArrangementsToggle");    // shows arrangementCombo
        QTRY_VERIFY(item(window, "libraryArrangementBar")->isVisible());

        QList<QQuickItem *> combos;
        forEachItem(window->contentItem(), [&](QQuickItem *i) {
            if (i->isVisible() && i->inherits("QQuickComboBox"))
                combos.append(i);
        });
        QVERIFY(combos.contains(item(window, "previewModeToggle")));
        QVERIFY(combos.contains(item(window, "arrangementCombo")));

        for (QQuickItem *combo : std::as_const(combos)) {
            const QString name = combo->objectName().isEmpty() ? combo->metaObject()->className()
                                                               : combo->objectName();
            const QString failure = popupHoldsTheKeys(window, combo->property("popup").value<QObject *>());
            QVERIFY2(failure.isEmpty(), qPrintable(name + ": " + failure));
        }
    }

    // A combo box with focus keeps Esc and the arrow keys while its popup is open. A popup that
    // opens while its combo box has no focus takes the focus, so Esc still closes it (#449).
    void aComboBoxPopupGetsEscWithOrWithoutFocus()
    {
        QQmlComponent component(m_engine.get());
        component.setData(R"(
            import QtQuick
            import Visualis.Ui
            Window {
                width: 300; height: 300; visible: true
                VComboBox { objectName: "combo"; width: 200; model: ["One", "Two", "Three"] }
            })", QUrl());
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QQuickItem *combo = findItem(window->contentItem(), "combo");
        auto *popup = combo->property("popup").value<QObject *>();

        click(window, combo);
        QTRY_VERIFY(popup->property("opened").toBool());
        QVERIFY(combo->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(combo->property("highlightedIndex").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());

        combo->setFocus(false);
        QVERIFY(!combo->hasActiveFocus());
        QVERIFY(QMetaObject::invokeMethod(popup, "open"));
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
    }

private:
    // Picks `name` in the rail's picker with the mouse.
    void pick(QQuickWindow *window, const QString &name)
    {
        QVERIFY2(pickWithMouse(window, item(window, "previewModeToggle"), name), qPrintable(name));
    }

    StageLayout *stageLayout() const
    {
        return m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
    }

    // A new session on the same library, as after quitting and starting again.
    void restart()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        if (!m_songs->openLibrary(m_dir.filePath(QString::number(m_libraries))))
            qFatal("the library didn't reopen");
    }

    PreviewLayout *preview() const
    {
        return m_engine->singletonInstance<PreviewLayout *>("Visualis.Ui", "PreviewLayout");
    }

    TemplateLibrary *templates() const
    {
        return m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
    }

    // A stage template in the test's library: the current slide on top, the next large in the lower right.
    QString saveStageTemplate(const QString &name)
    {
        Template t;
        t.name = name;
        t.kind = TemplateKind::Stage;
        RegionStyle big;
        big.frame = QRectF(0.5, 0.5, 0.4, 0.4);
        TextRegion next{"big", "Next", big, {}};
        next.source = RegionSource::NextSlide;
        TextRegion now{"now", "Now", RegionStyle{}, {}};
        now.style.frame = QRectF(0.05, 0.05, 0.9, 0.4);
        now.source = RegionSource::CurrentSlide;
        t.regions << now << next;
        const TemplateStore::Result r = templates()->save(t);
        if (!r.ok)
            qFatal("%s", qPrintable(r.error));
        return t.id.toString(QUuid::WithoutBraces);
    }
};

QTEST_MAIN(PreviewPickerTest)
#include "tst_previewpicker.moc"
