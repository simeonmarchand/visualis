// SlideEditorShell (#181): the slide editor works for any SlideSession, not just songs. A fake
// non-song session with three regions (a scripture-style main + reference + attribution) drives
// the shell's Objects panel, canvas selection, and Box/Text inspector.
#include "library/slidesession.h"
#include "live/liveitem.h"
#include "template/templatejson.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "testkeychain.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

// A passage-like document: one group of two slides over a three-region template. Records the
// edits the shell sends so tests can see what reached the session.
class FakeSlideSession : public SlideSession
{
    Q_OBJECT

public:
    FakeSlideSession()
    {
        // Each region in its own place, so the canvas shows which one it's editing.
        const struct { const char *id, *name; QRectF frame; } regions[] = {
            {"main", "Main", {0.1, 0.1, 0.8, 0.5}},
            {"reference", "Reference", {0.1, 0.65, 0.8, 0.1}},
            {"attribution", "Attribution", {0.5, 0.8, 0.4, 0.1}},
        };
        for (const auto &region : regions) {
            TextRegion r;
            r.id = QString::fromLatin1(region.id);
            r.name = QString::fromLatin1(region.name);
            r.style.frame = region.frame;
            m_template.regions << r;
        }
        m_slides << QStringLiteral("In the beginning was the Word") << QStringLiteral("and the Word was with God");
    }

    QStringList editedPaths;
    QString lastRegionEdited;
    QStringList framedRegions;   // the region each drag or nudge moved
    QStringList textWrites;      // "<document>: <text>" per setSlideText

    // Opens another document the way SongEditor::setSongId does: leavingDocument while the
    // old one is still open, then changed.
    void openDocument(const QString &id)
    {
        emit leavingDocument();
        m_documentId = id;
        emit changed();
        emit selectionChanged();
    }

    QString documentId() const override { return m_documentId; }
    bool loaded() const override { return true; }
    QString title() const override { return QStringLiteral("John 1:1"); }
    QVariantList previewSlides() const override
    {
        QList<LiveSlide> live;
        for (int i = 0; i < m_slides.size(); ++i) {
            Content content;
            for (const TextRegion &r : m_template.regions)
                content.regions.insert(r.id, {r.id == QStringLiteral("main") ? m_slides[i] : r.name, r.style});
            live << LiveSlide{SongSlide{m_slides[i], m_group, QStringLiteral("Passage"), {}, 0, i, int(m_slides.size())}, content};
        }
        QVariantList list = slideMaps(live);
        for (int i = 0; i < list.size(); ++i) {
            QVariantMap map = list[i].toMap();
            map.insert("key", key(i));
            map.insert("groupId", m_group.toString(QUuid::WithoutBraces));
            map.insert("indexInGroup", i);
            map.insert("overrides", 0);
            map.insert("enabled", true);
            map.insert("backgroundId", QString());
            map.insert("hasBackground", false);
            map.insert("notes", QString());
            map.insert("hasNotes", false);
            list[i] = map;
        }
        return list;
    }
    QStringList selectedKeys() const override { return m_selected; }
    QString activeSlideKey() const override { return m_selected.isEmpty() ? key(0) : m_selected.first(); }
    QVariantList regions() const override
    {
        QVariantList list;
        for (const TextRegion &r : m_template.regions)
            list.append(QVariantMap{{"id", r.id}, {"name", r.name}});
        return list;
    }
    double safeAreaX() const override { return m_template.safeAreaX; }
    double safeAreaY() const override { return m_template.safeAreaY; }
    bool hasCopiedStyle() const override { return false; }
    QString regionId() const override { return m_regionId; }
    void selectRegion(const QString &id) override
    {
        m_regionId = id;
        emit selectionChanged();
    }
    QVariantMap slideStyle() const override
    {
        if (m_selected.isEmpty())
            return {};
        for (const TextRegion &r : m_template.regions) {
            if (r.id == m_regionId)
                return regionStyleToJson(r.style).toVariantMap();
        }
        return {};
    }
    QStringList overriddenProperties() const override { return {}; }
    QStringList mixedProperties() const override { return {}; }
    QVariantMap slideTransition() const override { return transitionToJson(Transition{}).toVariantMap(); }
    bool slideTransitionOverridden() const override { return false; }
    bool slideTransitionMixed() const override { return false; }
    int maxTransitionMs() const override { return 10000; }
    bool slideEnabled() const override { return true; }
    bool slideEnabledMixed() const override { return false; }
    QString slideBackgroundId() const override { return {}; }
    bool slideBackgroundMixed() const override { return false; }
    QString slideNotes() const override { return {}; }
    bool slideNotesMixed() const override { return false; }
    int maxSlideNotesLength() const override { return 4000; }

    QString addSlide(const QString &, int) override { return {}; }
    QString addGroup(const QString &, const QString &) override { return {}; }
    QString duplicateSlide(const QString &) override { return {}; }
    bool removeSlide(const QString &) override { return false; }
    bool setSlideText(const QString &, const QString &text) override
    {
        textWrites << m_documentId + ": " + text;
        return true;
    }
    QString splitSlideText(const QString &, const QString &, int) override { return {}; }
    QVariantMap dragSlideFrame(const QRectF &, int, double, double, bool, double, double) override
    {
        framedRegions << m_regionId;
        return {};
    }
    QVariantMap previewDragFrame(const QRectF &start, int, double dx, double dy, bool, double, double) const override
    {
        return {{"frame", start.translated(dx, dy)}, {"snapX", false}, {"snapY", false}};
    }
    QVariantMap nudgeSlideFrame(double, double, bool) override
    {
        framedRegions << m_regionId;
        return {};
    }
    void alignSelectedFrame(const QString &) override {}
    void resetSlideFrame() override {}
    bool copySlideStyle(const QString &) override { return false; }
    bool pasteSlideStyle() override { return false; }
    void setSlideTextSize(double, bool) override {}
    void setSlideFixedScaling(bool) override {}
    void selectSlide(const QString &k, bool extend) override
    {
        if (!extend)
            m_selected.clear();
        if (!m_selected.contains(k))
            m_selected << k;
        emit selectionChanged();
    }
    void clearSelection() override
    {
        m_selected.clear();
        emit selectionChanged();
    }
    void setSlideProperty(const QString &path, const QVariant &) override
    {
        editedPaths << path;
        lastRegionEdited = m_regionId;
    }
    void resetSlideProperty(const QString &) override {}
    void resetSlides() override {}
    void setSlideTransition(const QVariantMap &) override {}
    void resetSlideTransition() override {}
    void setSlideEnabled(bool) override {}
    void setSlideBackground(const QString &) override {}
    void setSlideNotes(const QString &) override {}
    bool flush() override { return true; }

private:
    QString key(int i) const { return m_group.toString(QUuid::WithoutBraces) + ":" + QString::number(i); }

    Template m_template;
    QStringList m_slides;
    QUuid m_group = QUuid::createUuid();
    QStringList m_selected;
    QString m_regionId = QStringLiteral("main");
    QString m_documentId = QStringLiteral("passage-1");
};

// By the visual tree: view delegates have no QObject parent.
QQuickItem *findItem(QQuickItem *item, const char *name)
{
    if (item->objectName() == QLatin1String(name))
        return item;
    for (QQuickItem *child : item->childItems()) {
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

void click(QQuickWindow *window, QQuickItem *item)
{
    QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

QStringList tabTexts(QQuickItem *tabs)
{
    QStringList out;
    for (const QVariant &v : tabs->property("model").toList())
        out << v.toMap().value("text").toString();
    return out;
}

} // namespace

class SlideEditorShellTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }

    void init()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_session = std::make_unique<FakeSlideSession>();
        QQmlComponent component(m_engine.get());
        component.setData(R"(
            import QtQuick
            import Visualis.Ui
            Window {
                width: 1280; height: 800; visible: true
                required property SlideSession session
                SlideEditorShell {
                    objectName: "shell"
                    anchors.fill: parent
                    session: parent.Window.window.session
                    documentTabTitle: "Passage"
                    documentPanel: Component {
                        Rectangle {
                            objectName: "passagePanel"
                            implicitHeight: 40
                            property int applied: 0
                            function applyPendingFields() { ++applied }
                        }
                    }
                }
            }
        )", QUrl(QStringLiteral("qrc:/tst_slideeditorshell.qml")));
        m_window.reset(qobject_cast<QQuickWindow *>(
            component.createWithInitialProperties({{"session", QVariant::fromValue<QObject *>(m_session.get())}})));
        QVERIFY2(m_window, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        m_shell = findItem(m_window->contentItem(), "shell");
        QVERIFY(m_shell);
    }

    void cleanup()
    {
        m_window.reset();
        m_engine.reset();
        m_session.reset();
    }

    // With nothing on the canvas selected, the first inspector tab is the document's own panel.
    void documentTabShowsTheSuppliedPanel()
    {
        QQuickItem *tabs = findItem(m_shell, "inspectorTabs");
        QVERIFY(tabs);
        QCOMPARE(tabTexts(tabs), (QStringList{"Passage", "Slide"}));
        QQuickItem *panel = findItem(m_shell, "passagePanel");
        QVERIFY(panel);
        QTRY_VERIFY(panel->isVisible());
    }

    // Every region of the document's template is an object: picking one selects it for the
    // Box/Text inspector, and a Text edit applies to that region.
    void objectsListsEveryRegionAndTextEditsTheChosenOne()
    {
        for (const char *name : {"slideObject_main", "slideObject_reference", "slideObject_attribution"})
            QTRY_VERIFY2(findItem(m_shell, name), name);

        click(m_window.get(), findItem(m_shell, "slideObject_reference"));
        QCOMPARE(m_session->regionId(), QStringLiteral("reference"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QCOMPARE(tabTexts(findItem(m_shell, "inspectorTabs")), (QStringList{"Box", "Text"}));

        QQuickItem *objectText = findItem(m_shell, "textInspectorTab");
        QVERIFY(objectText);
        QQuickItem *bold = findItem(objectText, "formatBoldButton");
        QVERIFY(bold);
        QTRY_VERIFY(bold->isVisible());
        click(m_window.get(), bold);
        QCOMPARE(m_session->editedPaths, QStringList{"weight"});
        QCOMPARE(m_session->lastRegionEdited, QStringLiteral("reference"));
    }

    // With a non-main region chosen, clicking its box on the canvas selects it as the object.
    void canvasSelectsANonMainRegion()
    {
        m_session->selectRegion(QStringLiteral("attribution"));
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(box);
        QTRY_VERIFY(box->isVisible());
        click(m_window.get(), box);
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QCOMPARE(m_session->regionId(), QStringLiteral("attribution"));
        QCOMPARE(tabTexts(findItem(m_shell, "inspectorTabs")), (QStringList{"Box", "Text"}));
    }

    // A region picked in Objects is the one the canvas shows and moves: its box sits at that
    // region's frame, and arrow nudges and drags go to it.
    void canvasMovesTheRegionPickedInObjects()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_attribution"));
        click(m_window.get(), findItem(m_shell, "slideObject_attribution"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());

        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(artboard && box);
        QTRY_COMPARE(qRound(box->x()), qRound(artboard->width() * 0.5));
        QCOMPARE(qRound(box->y()), qRound(artboard->height() * 0.8));

        QTest::keyClick(m_window.get(), Qt::Key_Right);
        QCOMPARE(m_session->framedRegions, QStringList{"attribution"});

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(10, 0));
        QTest::mouseMove(m_window.get(), from + QPoint(20, 0));
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 0));
        QVERIFY(m_session->framedRegions.size() > 1);
        QCOMPARE(QSet<QString>(m_session->framedRegions.cbegin(), m_session->framedRegions.cend()), QSet<QString>{"attribution"});
    }

    // A save that lands mid-drag (a style edit's deferred save) refreshes the slides with the
    // same slide, region and selection; the drag carries on and commits on release.
    void aSaveLandingMidDragDoesNotCancelIt()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(box && stage);

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(10, 0));
        QTest::mouseMove(m_window.get(), from + QPoint(20, 0));
        QTRY_VERIFY(stage->property("dragging").toBool());
        emit m_session->changed();
        emit m_session->selectionChanged();
        QVERIFY(stage->property("dragging").toBool());
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 0));
        QCOMPARE(m_session->framedRegions, QStringList{"main"});   // the commit on release
    }

    // A real switch mid-drag (another region, another slide) still cancels it: nothing is
    // moved on release.
    void switchingRegionOrSlideMidDragCancelsIt_data()
    {
        QTest::addColumn<QString>("switchTo");
        QTest::newRow("region") << "region";
        QTest::newRow("slide") << "slide";
    }

    void switchingRegionOrSlideMidDragCancelsIt()
    {
        QFETCH(QString, switchTo);
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(box && stage);

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(10, 0));
        QTest::mouseMove(m_window.get(), from + QPoint(20, 0));
        QTRY_VERIFY(stage->property("dragging").toBool());
        if (switchTo == "region")
            m_session->selectRegion(QStringLiteral("reference"));
        else
            m_session->selectSlide(m_session->previewSlides().value(1).toMap().value("key").toString(), false);
        QVERIFY(!stage->property("dragging").toBool());
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 0));
        QVERIFY(m_session->framedRegions.isEmpty());
    }

    // What's typed in the document panel is applied before a save, before leaving the
    // document, and before a slide changes.
    void documentPanelFieldsApplyOnEveryWayOut()
    {
        QQuickItem *panel = findItem(m_shell, "passagePanel");
        QVERIFY(panel);
        auto applied = [&] { return panel->property("applied").toInt(); };

        int before = applied();
        QVERIFY(QMetaObject::invokeMethod(m_shell, "commitPending"));
        QCOMPARE(applied(), before + 1);

        before = applied();
        emit m_session->leavingDocument();
        QCOMPARE(applied(), before + 1);

        before = applied();
        QQuickItem *add = findItem(m_shell, "addSlideButton");
        QVERIFY(add);
        click(m_window.get(), add);
        QTRY_VERIFY(applied() > before);

        // The canvas selecting the shown slide (a click on the artboard clear of every region).
        m_session->clearSelection();
        before = applied();
        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QVERIFY(artboard);
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {},
                          artboard->mapToScene(QPointF(artboard->width() * 0.2, artboard->height() * 0.95)).toPoint());
        QTRY_COMPARE(m_session->selectedKeys().size(), 1);
        QVERIFY(applied() > before);
    }

    // Folded sections belong to one document: another one opens with none folded.
    void openingAnotherDocumentUnfoldsTheStrip()
    {
        QQuickItem *strip = findItem(m_shell, "slideStrip");
        QVERIFY(strip);
        QVERIFY(QMetaObject::invokeMethod(strip, "toggleSection", Q_ARG(QString, QStringLiteral("0:passage"))));
        QVERIFY(!strip->property("collapsedSections").toMap().isEmpty());
        m_session->openDocument(QStringLiteral("passage-2"));
        QVERIFY(strip->property("collapsedSections").toMap().isEmpty());
    }

    // Canvas text being typed when another document opens is saved to the document it was
    // typed in, never to the one that opens.
    void inlineTextGoesToTheDocumentItWasTypedIn()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QQuickItem *inlineEditor = findItem(m_shell, "inlineSlideEditor");
        QVERIFY(inlineEditor);
        QTRY_VERIFY(inlineEditor->isVisible());
        QTest::keyClick(m_window.get(), Qt::Key_Exclam);

        m_session->openDocument(QStringLiteral("passage-2"));
        QCOMPARE(m_session->textWrites, QStringList{"passage-1: In the beginning was the Word!"});
        QVERIFY(!m_shell->property("objectSelected").toBool());
    }

    // Everything the shell's QML calls on its session is part of SlideSession, so it works for
    // any document, not only through a SongEditor's extra members.
    void shellQmlCallsOnlySlideSession_data() { shellQmlNamesNoSongFields_data(); }

    void shellQmlCallsOnlySlideSession()
    {
        QFETCH(QString, file);
        QFile f(QStringLiteral(QML_DIR "/") + file);
        QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(f.fileName()));
        static const QRegularExpression comment(QStringLiteral("//[^\n]*"));
        const QString code = QString::fromUtf8(f.readAll()).remove(comment);
        const QMetaObject &meta = SlideSession::staticMetaObject;
        static const QRegularExpression use(QStringLiteral(R"(\bsession\.(\w+))"));
        for (auto it = use.globalMatch(code); it.hasNext();) {
            const QString member = it.next().captured(1);
            bool found = meta.indexOfProperty(member.toLatin1()) >= 0;
            for (int i = 0; !found && i < meta.methodCount(); ++i)
                found = meta.method(i).name() == member.toLatin1();
            QVERIFY2(found, qPrintable(file + " calls session." + member + ", which SlideSession doesn't have"));
        }
    }

    // The shell is document-agnostic: none of its QML names a song-only field or song section (#181).
    void shellQmlNamesNoSongFields_data()
    {
        QTest::addColumn<QString>("file");
        for (const char *f : {"SlideEditorShell.qml", "SlideStrip.qml", "SlideCanvas.qml", "SlideInspector.qml",
                              "BoxStylePanel.qml", "TextStylePanel.qml"})
            QTest::newRow(f) << QString::fromLatin1(f);
    }

    void shellQmlNamesNoSongFields()
    {
        QFETCH(QString, file);
        QFile f(QStringLiteral(QML_DIR "/") + file);
        QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(f.fileName()));
        static const QRegularExpression comment(QStringLiteral("//[^\n]*"));
        const QString code = QString::fromUtf8(f.readAll()).remove(comment);
        static const QRegularExpression songField(
            QStringLiteral(R"(\b(SongEditor|songId|ccli\w*|authors|copyright|setCredits|setTitle|arrangement\w*|Arrangement\w*|deleteSong|sequence|addStep|removeStep|moveStep|templateId|Verse|Chorus|Bridge)\b)"));
        const QRegularExpressionMatch m = songField.match(code);
        QVERIFY2(!m.hasMatch(), qPrintable(file + " names " + m.captured(0)));
    }

private:
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<FakeSlideSession> m_session;
    std::unique_ptr<QQuickWindow> m_window;
    QQuickItem *m_shell = nullptr;
};

QTEST_MAIN(SlideEditorShellTest)
#include "tst_slideeditorshell.moc"
