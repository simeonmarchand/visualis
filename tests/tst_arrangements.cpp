#include "operatorharness.h"

#include "library/arrangementeditor.h"
#include "live/airguard.h"
#include "otherprogram.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QSignalSpy>
#include <QtQml/qqmlextensionplugin.h>

#include <functional>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Inline Show-mode Arrangements bar (#189): ArrangementEditor + ServiceList::setItemArrangement
// across Library songs, Service song items, Planning Center custom sequences, busy DB locks,
// and live-output safety.
class ArrangementsTest : public OperatorHarness
{
    Q_OBJECT

private:
    QString createMultiGroupSong(const QString &title = QStringLiteral("Test Song"))
    {
        const QString lyrics = QStringLiteral(
            "[Verse 1]\nLine V1\n\n"
            "[Chorus]\nLine C1\n\n"
            "[Bridge]\nLine B1");
        if (!m_songs->createFromPaste(title, lyrics))
            return {};
        return m_songs->selectedId();
    }

    static QStringList sequenceLabels(const ArrangementEditor &editor)
    {
        QStringList labels;
        for (const QVariant &v : editor.sequence())
            labels << v.toMap().value(QStringLiteral("label")).toString();
        return labels;
    }

    static QString idOf(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

    static QStringList slideLabels(const QVariantList &slides)
    {
        QStringList labels;
        for (const QVariant &v : slides)
            labels << v.toMap().value(QStringLiteral("groupLabel")).toString();
        return labels;
    }

    // Drags `chip` from `grab` onto the left edge of `target` in steps, like a hand, and releases.
    // False if it picked up another chip or wouldn't drop in `slot`. On a slow CI runner a drag
    // once pressed a Chorus chip instead of Bridge (#216), so positions are read only once the
    // window has finished laying out.
    [[nodiscard]] static bool dragChip(QQuickWindow *window, QQuickItem *bar, QQuickItem *chip, QPointF grab,
                                       QQuickItem *target, const QString &label, int slot)
    {
        // A frame renders only after every pending polish (the chips' Flow layout) has run. The
        // first frame may have been polished before the last change, so wait for a second.
        QSignalSpy frames(window, &QQuickWindow::frameSwapped);
        for (int n = 1; n <= 2; ++n) {
            window->update();
            if (!QTest::qWaitFor([&] { return frames.count() >= n; })) {
                qWarning() << "no frame rendered before the drag";
                return false;
            }
        }
        const QPoint from = chip->mapToScene(grab).toPoint();
        const QPoint to = target->mapToScene(QPointF(4, target->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        constexpr int steps = 5;
        for (int i = 1; i <= steps; ++i)
            QTest::mouseMove(window, from + (to - from) * i / steps);
        // Mouse events are delivered synchronously, so the bar's drag state is final here.
        QQuickItem *ghost = findItem(bar, "arrangementDragGhostLabel");
        const QString dragged = ghost && bar->property("dragging").toBool() ? ghost->property("text").toString() : QString();
        const int dropSlot = bar->property("dropSlot").toInt();
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        if (dragged != label || dropSlot != slot) {
            qWarning() << "dragged" << dragged << "to slot" << dropSlot << "instead of" << label << "to slot" << slot;
            return false;
        }
        return QTest::qWaitFor([bar] { return !bar->property("dragging").toBool(); });
    }

    // Opens the bar's editor on a song, or on item `itemId` of the open service.
    void openEditor(ArrangementEditor &editor, const QString &songId, const QString &itemId = {})
    {
        editor.setStores(m_songs, m_services);
        editor.setSongId(songId);
        if (!itemId.isEmpty()) {
            editor.setServiceId(m_services->openId());
            editor.setItemId(itemId);
        }
        editor.setActive(true);
    }

    // Adds the song to a new service, with a Planning Center order. Returns the item's id, or "" on failure.
    QString addWithOrder(const QString &songId, const QStringList &order)
    {
        if (!m_services->createService(QStringLiteral("Imported Sunday")) || !m_services->addSong(songId))
            return {};
        ServiceStore store(*m_songs->library());
        const QString serviceId = m_services->openId();
        std::optional<Service> service = store.load(QUuid::fromString(serviceId));
        if (!service)
            return {};
        service->items[0].customSequence = order;
        if (!store.save(*service).ok || !m_services->openService(serviceId))
            return {};
        return idOf(service->items[0].id);
    }

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // Library mode: editing Master auto-materializes "Default", supports create/rename/delete/
    // insert/move/remove, and immediately updates SongLibrary::selectedSlides.
    void libraryArrangementCrudAndReordering()
    {
        const QString songId = createMultiGroupSong();
        QVERIFY(!songId.isEmpty());
        QCOMPARE(slideLabels(m_songs->selectedSlides()), (QStringList{"Verse 1", "Chorus", "Bridge"}));

        ArrangementEditor editor;
        editor.setStores(m_songs, m_services);
        editor.setSongId(songId);
        QVERIFY(!editor.loaded());   // inactive until opened
        editor.setActive(true);
        QVERIFY(editor.loaded());
        QVERIFY(!editor.inService());
        QCOMPARE(editor.groups().size(), 3);
        QCOMPARE(editor.arrangements().size(), 1);
        QVERIFY(editor.arrangements()[0].toMap().value("isMaster").toBool());
        QCOMPARE(sequenceLabels(editor), (QStringList{"Verse 1", "Chorus", "Bridge"}));

        const QString chorusId = editor.groups()[1].toMap().value("id").toString();

        // Inserting Chorus at index 3 (append) materializes "Default" and updates selectedSlides.
        QVERIFY(editor.insertStep(chorusId, 3));
        QCOMPARE(editor.activeArrangementName(), QStringLiteral("Default"));
        QVERIFY(editor.activeIsNamed());
        QVERIFY(editor.activeIsDefault());
        QCOMPARE(sequenceLabels(editor), (QStringList{"Verse 1", "Chorus", "Bridge", "Chorus"}));
        QCOMPARE(slideLabels(m_songs->selectedSlides()), (QStringList{"Verse 1", "Chorus", "Bridge", "Chorus"}));

        // Reset back to Master order -> [Verse 1, Chorus, Bridge], then insert Chorus again.
        QVERIFY(editor.resetToMasterOrder());
        QCOMPARE(sequenceLabels(editor), (QStringList{"Verse 1", "Chorus", "Bridge"}));
        QVERIFY(editor.insertStep(chorusId, 3));

        // Move Bridge (index 2) to index 0 -> [Bridge, Verse 1, Chorus, Chorus].
        QVERIFY(editor.moveStep(2, 0));
        QCOMPARE(sequenceLabels(editor), (QStringList{"Bridge", "Verse 1", "Chorus", "Chorus"}));
        QCOMPARE(slideLabels(m_songs->selectedSlides()), (QStringList{"Bridge", "Verse 1", "Chorus", "Chorus"}));

        // Remove duplicate Chorus at index 3 -> [Bridge, Verse 1, Chorus].
        QVERIFY(editor.removeStep(3));
        QCOMPARE(sequenceLabels(editor), (QStringList{"Bridge", "Verse 1", "Chorus"}));

        // Create a named arrangement ("Acoustic"): copies active order and becomes active & default.
        const QString acousticId = editor.createArrangement(QStringLiteral("  Acoustic  "));
        QVERIFY(!acousticId.isEmpty());
        QCOMPARE(editor.activeArrangementId(), acousticId);
        QCOMPARE(editor.activeArrangementName(), QStringLiteral("Acoustic"));
        QCOMPARE(editor.arrangements().size(), 2);

        // Insert Verse 1 at index 1 inside Acoustic only; Default keeps its own order.
        const QString verseId = editor.groups()[0].toMap().value("id").toString();
        QVERIFY(editor.insertStep(verseId, 1));
        QCOMPARE(sequenceLabels(editor), (QStringList{"Bridge", "Verse 1", "Verse 1", "Chorus"}));

        // Rename Acoustic -> "Unplugged".
        QVERIFY(editor.renameArrangement(acousticId, QStringLiteral("Unplugged")));
        QCOMPARE(editor.activeArrangementName(), QStringLiteral("Unplugged"));

        // Switch back to Default; slides revert to Default's order.
        const QString defaultId = editor.arrangements()[0].toMap().value("id").toString();
        QVERIFY(editor.selectArrangement(defaultId));
        QCOMPARE(editor.activeArrangementId(), defaultId);
        QCOMPARE(sequenceLabels(editor), (QStringList{"Bridge", "Verse 1", "Chorus"}));
        QCOMPARE(slideLabels(m_songs->selectedSlides()), (QStringList{"Bridge", "Verse 1", "Chorus"}));

        // Delete Unplugged -> only Default remains.
        QVERIFY(editor.deleteArrangement(acousticId));
        QCOMPARE(editor.arrangements().size(), 1);
    }

    // Service mode: switching/creating an arrangement binds only that service item without
    // overriding the song's library default, and keeps live output safe (never blanks/jumps).
    void serviceItemArrangementScopingAndLiveSafety()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Service Song"));
        QVERIFY(!songId.isEmpty());
        QVERIFY(m_services->createService(QStringLiteral("Sunday")));
        const QString serviceId = m_services->openId();
        QVERIFY(m_services->addSong(songId));
        const QString itemId = m_services->items()[0].toMap().value("id").toString();

        // Take slide 1 (Chorus) live before editing arrangements.
        QVERIFY(m_services->goLive(0, 1));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));

        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(editor.loaded());
        QVERIFY(editor.inService());

        // Create "Sunday Special" and prepend Chorus in the service item.
        // Because the song had no prior arrangements, Master is preserved as "Default" so
        // Library slides are NEVER hijacked by a service-specific arrangement.
        const QString specialId = editor.createArrangement(QStringLiteral("Sunday Special"));
        QVERIFY(!specialId.isEmpty());
        QCOMPARE(m_services->items()[0].toMap().value("arrangementId").toString(), specialId);
        QVERIFY(!editor.activeIsDefault());

        const QString chorusId = editor.groups()[1].toMap().value("id").toString();
        QVERIFY(editor.insertStep(chorusId, 0));   // [Chorus, Verse 1, Chorus, Bridge]
        QCOMPARE(slideLabels(m_services->slidesFor(0)), (QStringList{"Chorus", "Verse 1", "Chorus", "Bridge"}));
        QCOMPARE(slideLabels(m_songs->selectedSlides()), (QStringList{"Verse 1", "Chorus", "Bridge"}));

        // Live output stayed on "Line C1" (ZERO jump or blank!) and tracked to index 2 so Next
        // continues seamlessly into Bridge.
        QVERIFY(m_live->hasSlide());
        QVERIFY(!m_live->textCleared());
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        QCOMPARE(m_live->slideIndex(), 2);

        // Switching the service item back to "Follow song default" unbinds item.arrangement.
        QVERIFY(editor.selectArrangement(QString()));
        QCOMPARE(m_services->items()[0].toMap().value("arrangementId").toString(), QString());
        QVERIFY(editor.activeIsDefault());
        QCOMPARE(slideLabels(m_services->slidesFor(0)), (QStringList{"Verse 1", "Chorus", "Bridge"}));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        QCOMPARE(m_live->slideIndex(), 1);

        // Select "Sunday Special" again and promote it to song default -> library updates too.
        QVERIFY(editor.selectArrangement(specialId));
        QVERIFY(editor.makeDefaultArrangement(specialId));
        QVERIFY(editor.activeIsDefault());
        QCOMPARE(slideLabels(m_songs->selectedSlides()), (QStringList{"Chorus", "Verse 1", "Chorus", "Bridge"}));

        // Deleting the active service item's arrangement falls back cleanly to "Default".
        QVERIFY(editor.deleteArrangement(specialId));
        QCOMPARE(m_services->items()[0].toMap().value("arrangementId").toString(), QString());
        QCOMPARE(editor.activeArrangementName(), QStringLiteral("Default"));
        QCOMPARE(slideLabels(m_services->slidesFor(0)), (QStringList{"Verse 1", "Chorus", "Bridge"}));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
    }

    // The editor asks before it removes the live group's only step. It has to check its own list of arrangements,
    // because the live copy of the song doesn't have the new default yet (#590).
    void theQuestionAboutTheLiveGroupSeesANewDefault()
    {
        const QString songId = createMultiGroupSong();
        ArrangementEditor library;
        openEditor(library, songId);
        const QString full = library.createArrangement(QStringLiteral("Full"));
        const QString brief = library.createArrangement(QStringLiteral("Short"));
        QVERIFY(library.selectArrangement(full));   // for a library song this makes it the default
        QVERIFY(m_songs->goLive(1));   // the chorus

        const AirGuard guard(m_live);
        const QString chorus = library.groups()[1].toMap().value("id").toString();
        const auto asks = [&](const ArrangementEditor &editor) {
            return guard.onAir().removingStep(songId, editor.activeArrangementId(), chorus, editor.sequence(), editor.arrangements());
        };
        QVERIFY(library.selectArrangement(brief));
        QCOMPARE(library.activeArrangementId(), brief);
        QVERIFY(asks(library));

        // When a service item's own arrangement is gone, its bar edits the default. The bar's list ends with
        // "Follow song default", which isn't an arrangement.
        ArrangementEditor service;
        service.setStores(m_songs, m_services);
        service.setSongId(songId);
        service.setServiceId(QUuid::createUuid().toString(QUuid::WithoutBraces));
        service.setItemId(QUuid::createUuid().toString(QUuid::WithoutBraces));
        service.setActive(true);
        service.setItemArrangementId(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QCOMPARE(service.arrangements().last().toMap().value("name").toString(), QStringLiteral("Follow song default"));
        QCOMPARE(service.activeArrangementId(), brief);
        QVERIFY(asks(service));
    }

    // A new default takes the live slide off the screen if the slide's group isn't in that arrangement. A service
    // item changes at once and a library song changes later, so the app asks the operator before the change (#591).
    void anotherDefaultIsAskedAboutBeforeTheLiveSlideGoes()
    {
        const QString songId = createMultiGroupSong();
        ArrangementEditor editor;
        openEditor(editor, songId);
        const QString full = editor.createArrangement(QStringLiteral("Full"));
        const QString brief = editor.createArrangement(QStringLiteral("Short"));
        QVERIFY(editor.removeStep(1));   // no chorus
        QVERIFY(editor.selectArrangement(full));
        const AirGuard guard(m_live);
        const auto asks = [&](const QString &id) { return guard.onAir().changingDefault(songId, id, editor.arrangements()); };

        QVERIFY(m_songs->goLive(1));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        QVERIFY(asks(brief));
        QVERIFY(!asks(full));
        QVERIFY(editor.selectArrangement(brief));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        Song song = m_songs->loadSong(QUuid::fromString(songId)).value();
        QVERIFY(m_songs->saveSlideOverrides(song).ok);   // the live copy catches up
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));

        QVERIFY(editor.selectArrangement(full));
        QVERIFY(m_services->createService(QStringLiteral("Sunday")));
        QVERIFY(m_services->addSong(songId));
        QVERIFY(m_services->goLive(0, 1));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        QVERIFY(asks(brief));
        QVERIFY(editor.makeDefaultArrangement(brief));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));   // at once

        // The live item's bar picks the arrangement of that item only.
        QVERIFY(editor.makeDefaultArrangement(full));
        QVERIFY(m_services->goLive(0, 1));
        const QString itemId = m_services->items()[0].toMap().value("id").toString();
        editor.setServiceId(m_services->openId());
        editor.setItemId(itemId);
        QVERIFY(guard.onAir().changingItemArrangement(itemId, brief, editor.arrangements()));
        QVERIFY(editor.selectArrangement(brief));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));
        QVERIFY(!asks(brief));   // the item doesn't follow the default any more
    }

    // Picking the entry that the live item already plays changes nothing, so the bar must not ask (#591).
    void pickingTheCurrentEntryAgainDoesntAsk()
    {
        const QString songId = createMultiGroupSong();
        QVERIFY(m_services->createService(QStringLiteral("Sunday")));
        QVERIFY(m_services->addSong(songId));
        QVERIFY(m_services->addSong(songId));
        const QString serviceId = m_services->openId();
        QString itemId = m_services->items()[0].toMap().value("id").toString();
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        const AirGuard guard(m_live);
        const auto asks = [&](const QString &name) {
            for (const QVariant &entry : editor.arrangements()) {
                if (entry.toMap().value("name").toString() == name)
                    return guard.onAir().changingItemArrangement(itemId, entry.toMap().value("id").toString(), editor.arrangements());
            }
            qWarning() << "no entry" << name;
            return true;
        };
        QVERIFY(m_services->goLive(0, 1));   // the chorus
        QCOMPARE(editor.activeArrangementName(), QStringLiteral("Master (all groups)"));
        QVERIFY(!asks("Master (all groups)"));
        QVERIFY(!guard.onAir().changingDefault(songId, QString(), editor.arrangements()));

        // The second item has a Planning Center order.
        ServiceStore store(*m_songs->library());
        Service service = store.load(QUuid::fromString(serviceId)).value();
        service.items[1].customSequence = {QStringLiteral("Chorus"), QStringLiteral("Verse 1"), QStringLiteral("Outro")};
        QVERIFY(store.save(service).ok);
        QVERIFY(m_services->openService(serviceId));
        itemId = m_services->items()[1].toMap().value("id").toString();
        editor.setItemId(itemId);
        QVERIFY(editor.activeIsCustom());
        QVERIFY(m_services->goLive(1, 0));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        QVERIFY(!asks("This service (Planning Center)"));
        QVERIFY(m_services->goLive(1, 2));   // a blank slide, because the song has no Outro
        QCOMPARE(m_live->currentText(), QString());
        QVERIFY(!asks("This service (Planning Center)"));
        QVERIFY(m_services->goLive(1, 0));

        // The item has its own arrangement.
        const QString brief = editor.createArrangement(QStringLiteral("Short"));   // chorus, verse
        QCOMPARE(editor.activeArrangementId(), brief);
        QVERIFY(!asks("Short"));
        QVERIFY(m_services->goLive(1, 1));   // the verse
        QVERIFY(!asks("Short"));
        QVERIFY(!asks("Follow song default"));   // all the groups

        // The item's own arrangement was deleted, so the item already follows the default. The menu still has the entry.
        const QString gone = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QVERIFY(m_services->setItemArrangement(serviceId, itemId, gone));
        QCOMPARE(editor.activeArrangementName(), QStringLiteral("Default"));
        QVERIFY(m_services->goLive(1, 2));   // the bridge
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));
        QVERIFY(!asks("Follow song default"));
        QVERIFY(asks("Short"));
        QVERIFY(editor.makeDefaultArrangement(brief));   // takes the bridge off
        QVERIFY(m_services->setItemArrangement(serviceId, itemId, editor.arrangements()[0].toMap().value("id").toString()));
        QVERIFY(m_services->goLive(1, 2));
        QVERIFY(asks("Follow song default"));

        // The live copy keeps its slides when its arrangement loses all its steps.
        QVERIFY(editor.selectArrangement(brief));
        QVERIFY(m_services->goLive(1, 0));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        QVERIFY(editor.removeStep(1) && editor.removeStep(0));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        QVERIFY(!asks("Short"));
    }

    // Another program can change the live item. The live copy stays as it is until an edit of the item, and picking
    // the entry that the menu shows as current is such an edit (#591).
    void pickingTheCurrentEntryAsksIfTheLiveCopyPlaysAnother()
    {
        const QString songId = createMultiGroupSong();
        QVERIFY(m_services->createService(QStringLiteral("Sunday")));
        QVERIFY(m_services->addSong(songId));
        const QString serviceId = m_services->openId(), itemId = m_services->items()[0].toMap().value("id").toString();
        ArrangementEditor editor;
        openEditor(editor, songId);
        const QString full = editor.createArrangement(QStringLiteral("Full"));
        const QString brief = editor.createArrangement(QStringLiteral("Short"));   // the default
        QVERIFY(editor.removeStep(1));   // no chorus
        QVERIFY(m_services->setItemArrangement(serviceId, itemId, full));
        QVERIFY(m_services->goLive(0, 1));   // the chorus

        ServiceStore store(*m_songs->library());
        Service service = store.load(QUuid::fromString(serviceId)).value();
        service.items[0].arrangement = QUuid();   // follows the default now
        QVERIFY(store.save(service).ok);
        QVERIFY(m_services->openService(serviceId));
        editor.setServiceId(serviceId);
        editor.setItemId(itemId);
        QCOMPARE(editor.activeArrangementId(), brief);
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));

        const AirGuard guard(m_live);
        QVERIFY(guard.onAir().changingItemArrangement(itemId, brief, editor.arrangements()));
        QVERIFY(editor.selectArrangement(brief));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));
    }

    // A Planning Center custom sequence displays as "This service (Planning Center)" and
    // materializes into a real named arrangement once edited (clearing customSequence).
    void pcoCustomSequenceMaterializesOnEdit()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("PCO Song"));
        QVERIFY(!addWithOrder(songId, {"Chorus", "Verse 1"}).isEmpty());
        const QVariantMap item = m_services->items()[0].toMap();
        QVERIFY(item.value("hasCustomSequence").toBool());
        QCOMPARE(slideLabels(m_services->slidesFor(0)), (QStringList{"Chorus", "Verse 1"}));

        ArrangementEditor editor;
        openEditor(editor, songId, item.value("id").toString());
        QVERIFY(editor.activeIsCustom());
        QCOMPARE(sequenceLabels(editor), (QStringList{"Chorus", "Verse 1"}));

        // Appending Bridge materializes a real arrangement and clears customSequence.
        const QString bridgeId = editor.groups()[2].toMap().value("id").toString();
        QVERIFY(editor.insertStep(bridgeId, -1));
        QVERIFY(!editor.activeIsCustom());
        QCOMPARE(editor.activeArrangementName(), QStringLiteral("This service"));
        QVERIFY(!m_services->items()[0].toMap().value("hasCustomSequence").toBool());
        QCOMPARE(slideLabels(m_services->slidesFor(0)), (QStringList{"Chorus", "Verse 1", "Bridge"}));
    }

    // Every edit to a Planning Center order stores it as an arrangement, without the steps that the song has no
    // group for. If one of those steps is live, the edit changes the slide on screen, so the app asks first (#595).
    void editingAPlanningCenterOrderAsksIfTheLiveSlideGoes_data()
    {
        using Edit = std::function<bool(ArrangementEditor &)>;
        QTest::addColumn<Edit>("edit");
        QTest::addColumn<QList<int>>("stepsAfter");   // of the steps in the bar: 0 is the verse, 1 the chorus
        QTest::addColumn<int>("live");
        QTest::addColumn<bool>("goes");
        const auto rows = [](const char *name, const Edit &edit, const QList<int> &after, bool verseGoes) {
            QTest::addRow("%s, blank step live", name) << edit << after << 0 << true;
            QTest::addRow("%s, verse live", name) << edit << after << 1 << verseGoes;
            QTest::addRow("%s, chorus live", name) << edit << after << 2 << false;
        };
        rows("add", [](ArrangementEditor &e) { return e.insertStep(e.groups()[0].toMap().value("id").toString(), -1); }, {0, 1, 0}, false);
        rows("move", [](ArrangementEditor &e) { return e.moveStep(0, 1); }, {1, 0}, false);
        rows("remove", [](ArrangementEditor &e) { return e.removeStep(0); }, {1}, true);
        rows("new", [](ArrangementEditor &e) { return !e.createArrangement("Sunday").isEmpty(); }, {0, 1}, false);
    }

    void editingAPlanningCenterOrderAsksIfTheLiveSlideGoes()
    {
        QFETCH(std::function<bool(ArrangementEditor &)>, edit);
        QFETCH(QList<int>, stepsAfter);
        QFETCH(int, live);
        QFETCH(bool, goes);
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Verse 1", "Chorus"});
        QVERIFY(!itemId.isEmpty());
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QCOMPARE(sequenceLabels(editor), (QStringList{"Verse 1", "Chorus"}));
        QStringList after;
        for (const int step : std::as_const(stepsAfter))
            after << editor.sequence()[step].toMap().value("groupId").toString();

        QVERIFY(m_services->goLive(0, live));
        const QString onScreen = m_live->currentText();
        QCOMPARE(onScreen, (QStringList{"", "Line V1", "Line C1"})[live]);
        const AirGuard guard(m_live);
        QCOMPARE(guard.onAir().changingItemOrder(itemId, after), goes);
        QVERIFY(edit(editor));
        QCOMPARE(m_live->currentText() != onScreen, goes);
        QCOMPARE(sequenceLabels(editor).size(), stepsAfter.size());
    }

    // Each way to change the order in the bar asks first. Cancel leaves the order as it was (#595).
    void theBarAsksBeforeAnEditDropsTheLiveBlankStep()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Blank Intro Song"));
        QVERIFY(!addWithOrder(songId, {"Intro", "Verse 1", "Chorus"}).isEmpty());
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        window->resize(1280, 800);
        QQuickItem *bar = nullptr;
        const auto openBar = [&] {   // with the blank step live
            m_services->select(0);
            QQuickItem *toggle = nullptr;
            return m_services->goLive(0, 0) && QTest::qWaitFor([&] {
                toggle = findItem(window->contentItem(), "gridArrangements0");
                bar = findItem(window->contentItem(), "serviceArrangementBar0");
                return toggle && toggle->isVisible() && bar && !bar->isVisible();
            }) && (click(window, toggle), QTest::qWaitFor([&] { return bar->isVisible() && findItem(bar, "sequenceStepChip_0"); }));
        };
        QVERIFY(openBar());

        QObject *question = nullptr;
        const auto asked = [&](const QString &title) {
            return QTest::qWaitFor([&] {
                question = bar->findChild<QObject *>("arrangementOrderDialog");
                return question && question->property("opened").toBool() && question->property("title").toString() == title;
            });
        };
        const auto cancelled = [&] {
            QTest::keyClick(window, Qt::Key_Return);   // Cancel is the default
            return QTest::qWaitFor([&] { return !question->property("visible").toBool(); })
                   && m_services->items()[0].toMap().value("hasCustomSequence").toBool() && m_live->currentText().isEmpty();
        };
        click(window, findItem(bar, "masterGroupChip_2"));
        QVERIFY(asked(QStringLiteral("Add \"Bridge\" to the order?")));
        QCOMPARE(question->property("message").toString(),
                 QStringLiteral("The live slide has no lyrics, and the new order leaves it out. Lyrics will appear on the screen. "
                                "This can't be undone."));
        snapshot(window, "arrangement-blank-step");
        QVERIFY(cancelled());
        click(window, findItem(bar, "removeStepButton_1"));
        QVERIFY(asked(QStringLiteral("Remove \"Chorus\" from the order?")));
        QVERIFY(cancelled());
        QQuickItem *chorus = findItem(bar, "sequenceStepChip_1");
        QVERIFY(dragChip(window, bar, chorus, QPointF(10, chorus->height() / 2), findItem(bar, "sequenceStepChip_0"), "Chorus", 0));
        QVERIFY(asked(QStringLiteral("Move \"Chorus\" in the order?")));
        QVERIFY(cancelled());
        const auto createSunday = [&] {
            QMetaObject::invokeMethod(bar, "beginCreate");
            findItem(bar, "arrangementNameInput")->setProperty("text", QStringLiteral("Sunday"));
            QTest::keyClick(window, Qt::Key_Return);
        };
        createSunday();
        QVERIFY(asked(QStringLiteral("Create the arrangement \"Sunday\"?")));
        QVERIFY(cancelled());

        click(window, findItem(bar, "masterGroupChip_2"));
        QVERIFY(asked(QStringLiteral("Add \"Bridge\" to the order?")));
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QTRY_COMPARE(slideLabels(m_services->slidesFor(0)), (QStringList{"Verse 1", "Chorus", "Bridge"}));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line V1"));

        // An order with no steps leaves the old slide up, so it's the next edit that takes the slide off.
        QVERIFY(!addWithOrder(songId, {"Intro", "Verse 1"}).isEmpty());
        QVERIFY(openBar());
        click(window, findItem(bar, "removeStepButton_0"));
        QVERIFY(asked(QStringLiteral("Remove \"Verse 1\" from the order?")));
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QTRY_VERIFY(!findItem(bar, "sequenceStepChip_0") && !question->property("visible").toBool());
        QVERIFY(m_live->currentText().isEmpty());
        createSunday();   // it has no steps either, so nothing asks
        QTRY_COMPARE(bar->property("activeArrangementName").toString(), QStringLiteral("Sunday"));
        click(window, findItem(bar, "masterGroupChip_1"));
        QVERIFY(asked(QStringLiteral("Add \"Chorus\" to the order?")));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!question->property("visible").toBool());
        click(window, findItem(bar, "resetArrangementButton"));
        QVERIFY(asked(QStringLiteral("Reset the order to all groups?")));
        QVERIFY(m_live->currentText().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QTRY_COMPARE(m_live->currentText(), QStringLiteral("Line V1"));
    }

    // The question before an arrangement is deleted names the items that lose it (#580).
    void theOpenServiceSaysWhichItemsUseAnArrangement()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Joy"));
        ArrangementEditor editor;
        openEditor(editor, songId);
        const QString main = editor.createArrangement(QStringLiteral("Main"));
        const QString brief = editor.createArrangement(QStringLiteral("Brief"));
        QVERIFY(!main.isEmpty() && !brief.isEmpty());
        QCOMPARE(m_services->arrangementUsedBy(songId, brief, false), QStringList());   // no service is open

        QVERIFY(m_services->createService(QStringLiteral("Sunday")));
        QVERIFY(m_services->addSong(songId));
        QVERIFY(m_services->addSong(songId));
        QCOMPARE(m_services->arrangementUsedBy(songId, brief, false), QStringList());
        QCOMPARE(m_services->arrangementUsedBy(songId, main, true),
                 (QStringList{"Joy", "Joy"}));

        const QString second = m_services->items()[1].toMap().value("id").toString();
        QVERIFY(m_services->setItemArrangement(m_services->openId(), second, brief));
        QCOMPARE(m_services->arrangementUsedBy(songId, brief, false), QStringList{"Joy"});
        QCOMPARE(m_services->arrangementUsedBy(songId, main, true), QStringList{"Joy"});
    }

    // SQLite Lock::NowOrBusy fails soft with a clear error message instead of blocking the GUI.
    void busyDatabaseFailsSoftWithoutBlocking()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Busy Song"));
        ArrangementEditor editor;
        openEditor(editor, songId);

        OtherProgram blocker(m_songs->library()->folder());
        QVERIFY(blocker.holdWriteLock());
        const QString created = editor.createArrangement(QStringLiteral("Blocked"));
        QVERIFY(created.isEmpty());
        QVERIFY(editor.error().contains(QStringLiteral("another program")));
        QCOMPARE(editor.arrangements().size(), 1);
        QVERIFY(blocker.releaseLock());
    }

    // #293: a chip for a group with no color (Blank) is grey, and an Intro chip keeps the ochre Misc color.
    void aChipForAGroupWithNoColorIsGrey()
    {
        QVERIFY(m_songs->createFromPaste(QStringLiteral("Uncolored"), QStringLiteral("Blank\n\nIntro\n\nVerse 1\nOne\n")));
        const QString songId = m_songs->selectedId();
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(window);
        m_services->showLibrarySong();
        m_songs->select(songId);

        QQuickItem *toggle = findItem(window->contentItem(), "libraryArrangementsToggle");
        QQuickItem *bar = findItem(window->contentItem(), "libraryArrangementBar");
        QVERIFY(toggle && bar);
        QTRY_VERIFY(toggle->isVisible());
        click(window, toggle);
        QTRY_VERIFY(bar->isVisible());
        QTRY_VERIFY(findItem(bar, "masterGroupChip_1") && findItem(bar, "sequenceStepChip_1"));

        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const QColor none = theme->property("groupNone").value<QColor>();
        const QColor misc = theme->property("groupMisc").value<QColor>();
        const auto accent = [&](const char *name) {
            QQuickItem *chip = findItem(bar, name);
            return chip ? chip->property("accentCol").value<QColor>() : QColor();
        };
        QCOMPARE(accent("masterGroupChip_0"), none);
        QCOMPARE(accent("masterGroupChip_1"), misc);
        QCOMPARE(accent("sequenceStepChip_0"), none);
        QCOMPARE(accent("sequenceStepChip_1"), misc);
    }

    // QML integration (Library Show mode): toggle inline drawer, create a named arrangement,
    // click a Master chip to append, drag a sequence chip to reorder, drag a Master chip into
    // a specific slot, and remove a step via its x button.
    void libraryShowModeInlineBarDragAndDrop()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Library Bar Song"));
        QVERIFY(!songId.isEmpty());

        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        window->resize(1280, 800);
        m_services->showLibrarySong();
        m_songs->select(songId);

        QQuickItem *toggle = findItem(window->contentItem(), "libraryArrangementsToggle");
        QQuickItem *bar = findItem(window->contentItem(), "libraryArrangementBar");
        QVERIFY(toggle && bar);
        QTRY_VERIFY(toggle->isVisible());
        QVERIFY(!bar->isVisible());

        // Toggle open.
        click(window, toggle);
        QTRY_VERIFY(bar->isVisible());
        QTRY_VERIFY(findItem(bar, "masterGroupChip_0") != nullptr);
        QTRY_VERIFY(findItem(bar, "sequenceStepChip_2") != nullptr);

        // Create a named arrangement inline ("Sunday").
        QQuickItem *newBtn = findItem(bar, "newArrangementButton");
        QVERIFY(newBtn && newBtn->isVisible());
        click(window, newBtn);
        QQuickItem *nameInput = findItem(bar, "arrangementNameInput");
        QQuickItem *saveBtn = findItem(bar, "saveArrangementNameButton");
        QVERIFY(nameInput && saveBtn);
        QTRY_VERIFY(nameInput->isVisible() && saveBtn->isVisible() && saveBtn->x() > nameInput->x());
        nameInput->setProperty("text", QStringLiteral("Sunday"));
        click(window, saveBtn);
        QTRY_VERIFY(!nameInput->isVisible());
        QCOMPARE(bar->property("activeArrangementName").toString(), QStringLiteral("Sunday"));

        // Click Master chip 1 (Chorus) -> appends Chorus to end -> [Verse 1, Chorus, Bridge, Chorus].
        QQuickItem *masterChorus = findItem(bar, "masterGroupChip_1");
        QVERIFY(masterChorus);
        click(window, masterChorus);
        QTRY_COMPARE(slideLabels(m_songs->selectedSlides()),
                     (QStringList{"Verse 1", "Chorus", "Bridge", "Chorus"}));

        // Drag sequence chip 2 (Bridge) to the left edge of chip 0 (Verse 1) -> moves Bridge to front.
        QQuickItem *step0 = findItem(bar, "sequenceStepChip_0");
        QQuickItem *step2 = findItem(bar, "sequenceStepChip_2");
        QVERIFY(step0 && step2);
        QVERIFY(dragChip(window, bar, step2, QPointF(10, step2->height() / 2), step0, QStringLiteral("Bridge"), 0));
        QTRY_COMPARE(slideLabels(m_songs->selectedSlides()),
                     (QStringList{"Bridge", "Verse 1", "Chorus", "Chorus"}));

        // Drag Master chip 0 (Verse 1) onto the left edge of step 0 (Bridge) -> inserts at index 0.
        QQuickItem *masterVerse = findItem(bar, "masterGroupChip_0");
        QQuickItem *firstStep = findItem(bar, "sequenceStepChip_0");
        QVERIFY(masterVerse && firstStep);
        QVERIFY(dragChip(window, bar, masterVerse, QPointF(masterVerse->width() / 2, masterVerse->height() / 2), firstStep,
                         QStringLiteral("Verse 1"), 0));
        QTRY_COMPARE(slideLabels(m_songs->selectedSlides()),
                     (QStringList{"Verse 1", "Bridge", "Verse 1", "Chorus", "Chorus"}));

        // Remove step 0 via its x button -> [Bridge, Verse 1, Chorus, Chorus].
        QQuickItem *remove0 = findItem(bar, "removeStepButton_0");
        QVERIFY(remove0);
        click(window, remove0);
        QTRY_COMPARE(slideLabels(m_songs->selectedSlides()),
                     (QStringList{"Bridge", "Verse 1", "Chorus", "Chorus"}));

        // Live keys remain responsive (Space advances once the song is live).
        QVERIFY(m_songs->goLive(0));
        QCOMPARE(m_live->slideIndex(), 0);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(m_live->slideIndex(), 1);
    }

    // QML integration (Service Show mode): song items expose an inline Arrangements toggle
    // while header items do not, and reordering updates the service grid in place.
    void serviceShowModeInlineBarWorksAndSkipsHeaders()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Service Bar Song"));
        QVERIFY(!songId.isEmpty());
        QVERIFY(m_services->createService(QStringLiteral("Sunday Service")));
        QVERIFY(m_services->addSong(songId));
        QVERIFY(m_services->addHeader(m_services->openId(), QStringLiteral("Offering")));

        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        window->resize(1280, 800);
        m_services->select(0);

        QQuickItem *songToggle = findItem(window->contentItem(), "gridArrangements0");
        QQuickItem *headerToggle = findItem(window->contentItem(), "gridArrangements1");
        QQuickItem *bar = findItem(window->contentItem(), "serviceArrangementBar0");
        QVERIFY(songToggle && bar);
        QTRY_VERIFY(songToggle->isVisible());
        QVERIFY(!bar->isVisible());
        if (headerToggle)
            QVERIFY(!headerToggle->isVisible());

        // Expand service song's inline Arrangements bar and click Master chip 2 (Bridge) to append.
        click(window, songToggle);
        QTRY_VERIFY(bar->isVisible());
        QQuickItem *masterBridge = findItem(bar, "masterGroupChip_2");
        QVERIFY(masterBridge);
        click(window, masterBridge);
        QTRY_COMPARE(slideLabels(m_services->slidesFor(0)),
                     (QStringList{"Verse 1", "Chorus", "Bridge", "Bridge"}));

        // Deleting that arrangement always asks first, whatever is live. The question says that the service
        // uses the arrangement (#580).
        QCOMPARE(m_live->slideIndex(), -1);
        const auto askToDelete = [&]() -> QObject * {
            click(window, findItem(bar, "deleteArrangementButton"));
            auto *question = bar->findChild<QObject *>("arrangementDeleteDialog");
            return question && QTest::qWaitFor([question] { return question->property("opened").toBool(); }) ? question : nullptr;
        };
        const QString name = bar->property("activeArrangementName").toString();
        QTRY_VERIFY(findItem(bar, "deleteArrangementButton")->isVisible());
        QObject *question = askToDelete();
        QVERIFY(question);
        QCOMPARE(question->property("title").toString(), QStringLiteral("Delete the arrangement \"%1\"?").arg(name));
        QCOMPARE(question->property("message").toString(),
                 QStringLiteral("\"Service Bar Song\" uses it in the open service. This can't be undone."));
        snapshot(window, "arrangement-delete");
        QTest::keyClick(window, Qt::Key_Return);   // Cancel is the default
        QTRY_VERIFY(!question->property("visible").toBool());
        QCOMPARE(bar->property("activeArrangementName").toString(), name);

        // The grid can reuse the row for another item while the question is open, so the question closes.
        QVERIFY(askToDelete());
        const QVariant itemId = bar->property("itemId");
        bar->setProperty("itemId", QStringLiteral("another item"));
        QTRY_VERIFY(!question->property("visible").toBool());
        bar->setProperty("itemId", itemId);
        QTRY_COMPARE(bar->property("activeArrangementName").toString(), name);

        // Taking the live group's only step out asks first, as in Edit.
        QVERIFY(m_services->goLive(0, 0));   // Verse 1
        QTRY_VERIFY(findItem(bar, "removeStepButton_0"));
        click(window, findItem(bar, "removeStepButton_0"));
        QObject *removal = nullptr;
        QTRY_VERIFY((removal = bar->findChild<QObject *>("arrangementOrderDialog")) && removal->property("opened").toBool());
        QVERIFY(removal->property("message").toString().endsWith("This can't be undone."));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!removal->property("visible").toBool());
        QCOMPARE(slideLabels(m_services->slidesFor(0)), (QStringList{"Verse 1", "Chorus", "Bridge", "Bridge"}));
        m_live->clearAll();

        QVERIFY(askToDelete());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QTRY_COMPARE(slideLabels(m_services->slidesFor(0)), (QStringList{"Verse 1", "Chorus", "Bridge"}));
        QVERIFY(bar->property("activeArrangementName").toString() != name);
    }

    // The live copy can have an older version of the arrangement it plays, and picking that arrangement again
    // replaces it (#591).
    void pickingTheLiveArrangementAsksIfItLostTheLiveGroup()
    {
        const QString songId = createMultiGroupSong();
        QVERIFY(m_services->createService(QStringLiteral("Sunday")));
        QVERIFY(m_services->addSong(songId));
        const QString serviceId = m_services->openId(), itemId = m_services->items()[0].toMap().value("id").toString();
        ArrangementEditor library;
        openEditor(library, songId);
        const QString full = library.createArrangement(QStringLiteral("Full"));
        const AirGuard guard(m_live);
        const auto asks = [&](const QString &id) { return guard.onAir().changingItemArrangement(itemId, id, library.arrangements()); };

        // Another program takes the chorus out of the arrangement.
        QVERIFY(m_services->setItemArrangement(serviceId, itemId, full));
        QVERIFY(m_services->goLive(0, 1));   // the chorus
        SongStore store(*m_songs->library());
        Song song = store.load(QUuid::fromString(songId)).value();
        song.arrangements[0].sequence.removeAt(1);
        QVERIFY(store.saveAlone(song, Library::Transaction::Lock::Wait).ok);
        library.reload();
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
        QVERIFY(asks(full));
        QVERIFY(m_services->setItemArrangement(serviceId, itemId, full));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));

        // The item switches to an arrangement with no steps, so the live copy stays on the old one. That one then
        // loses the bridge.
        const QString empty = library.createArrangement(QStringLiteral("Empty"));
        while (!library.sequence().isEmpty())
            QVERIFY(library.removeStep(0));
        QVERIFY(m_services->setItemArrangement(serviceId, itemId, empty));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));
        QVERIFY(!asks(full));
        QVERIFY(library.selectArrangement(full));
        QVERIFY(library.removeStep(1));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));
        QVERIFY(asks(full));
        QVERIFY(m_services->setItemArrangement(serviceId, itemId, full));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line V1"));
    }

    // The bar's menu and Set Default ask before they take the live slide off the screen (#591).
    void theBarAsksBeforeAnotherArrangementTakesTheLiveSlideOff()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Asked Song"));
        ArrangementEditor editor;
        openEditor(editor, songId);
        const QString full = editor.createArrangement(QStringLiteral("Full"));
        const QString brief = editor.createArrangement(QStringLiteral("Short"));
        QVERIFY(editor.removeStep(1));   // no chorus
        QVERIFY(editor.selectArrangement(full));

        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        window->resize(1280, 800);
        QQuickItem *bar = nullptr;
        QObject *question = nullptr;
        const auto pick = [&](int index) {
            QQuickItem *menu = findItem(bar, "arrangementCombo");
            return menu && menu->setProperty("currentIndex", index)
                   && QMetaObject::invokeMethod(menu, "activated", Q_ARG(int, index));
        };
        const auto asked = [&] {
            return QTest::qWaitFor([&] {
                question = bar->findChild<QObject *>("arrangementDefaultDialog");
                return question && question->property("opened").toBool();
            });
        };
        const auto closed = [&] { return QTest::qWaitFor([&] { return !question->property("visible").toBool(); }); };
        const auto defaultId = [&] { return idOf(m_songs->loadSong(QUuid::fromString(songId))->defaultArrangement); };

        // The menu of a library song picks the song's default.
        m_services->showLibrarySong();
        m_songs->select(songId);
        QVERIFY(m_songs->goLive(1));   // the chorus
        QQuickItem *toggle = findItem(window->contentItem(), "libraryArrangementsToggle");
        bar = findItem(window->contentItem(), "libraryArrangementBar");
        QVERIFY(toggle && bar);
        QTRY_VERIFY(toggle->isVisible());
        click(window, toggle);
        QTRY_COMPARE(bar->property("activeArrangementName").toString(), QStringLiteral("Full"));
        QVERIFY(pick(1));
        QVERIFY(asked());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Make \"Short\" the default?"));
        QCOMPARE(question->property("message").toString(),
                 QStringLiteral("The live slide, \"Line C1\", isn't in \"Short\". It will leave the screen."));
        snapshot(window, "arrangement-default");
        QTest::keyClick(window, Qt::Key_Return);   // Cancel is the default
        QVERIFY(closed());
        QCOMPARE(defaultId(), full);
        QCOMPARE(findItem(bar, "arrangementCombo")->property("currentIndex").toInt(), 0);
        QVERIFY(pick(1));
        QVERIFY(asked());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QCOMPARE(defaultId(), brief);
        QVERIFY(closed());
        QVERIFY(pick(0));   // it has the chorus
        QCOMPARE(defaultId(), full);

        // The menu of a live service item picks that item's arrangement.
        QVERIFY(m_services->createService(QStringLiteral("Sunday")));
        QVERIFY(m_services->addSong(songId));
        QVERIFY(m_services->addSong(songId));
        m_services->select(0);
        QVERIFY(m_services->goLive(0, 1));
        const auto itemArrangement = [&](int item) { return m_services->items()[item].toMap().value("arrangementId").toString(); };
        const auto openBar = [&](int item) {
            bar = nullptr;
            QQuickItem *button = nullptr;
            const QString n = QString::number(item);
            return QTest::qWaitFor([&] {
                button = findItem(window->contentItem(), qPrintable("gridArrangements" + n));
                bar = findItem(window->contentItem(), qPrintable("serviceArrangementBar" + n));
                return button && bar && button->isVisible();
            }) && (click(window, button), QTest::qWaitFor([&] { return bar->isVisible(); }));
        };
        QVERIFY(openBar(0));
        QVERIFY(pick(1));
        QVERIFY(asked());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Switch to \"Short\"?"));
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(closed());
        QCOMPARE(itemArrangement(0), QString());
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));

        // Set Default in another item's bar changes the live item, because the live item follows the default.
        QVERIFY(openBar(1));
        QVERIFY(pick(1));   // the second item isn't live
        QCOMPARE(itemArrangement(1), brief);
        QTRY_VERIFY(findItem(bar, "defaultArrangementButton")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(findItem(bar, "defaultArrangementButton"), "clicked"));
        QVERIFY(asked());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Make \"Short\" the default?"));
        QCOMPARE(defaultId(), full);
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QCOMPARE(defaultId(), brief);
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));

        // For "Follow song default", the question names the default.
        QVERIFY(m_services->setItemArrangement(m_services->openId(), m_services->items()[0].toMap().value("id").toString(), full));
        QVERIFY(m_services->goLive(0, 1));
        bar = findItem(window->contentItem(), "serviceArrangementBar0");
        QVERIFY((bar && bar->isVisible()) || openBar(0));
        QTRY_COMPARE(findItem(bar, "arrangementCombo")->property("count").toInt(), 3);
        QVERIFY(pick(2));
        QVERIFY(asked());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Switch to \"Short\"?"));
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QCOMPARE(itemArrangement(0), QString());
        QCOMPARE(m_live->currentText(), QStringLiteral("Line B1"));
        QVERIFY(closed());

        // The question closes if an edit elsewhere puts the live slide in the arrangement, or deletes it.
        QVERIFY(m_services->setItemArrangement(m_services->openId(), m_services->items()[0].toMap().value("id").toString(), full));
        QVERIFY(m_services->goLive(0, 1));
        QVERIFY(pick(1));
        QVERIFY(asked());
        QVERIFY(editor.insertStep(editor.groups()[1].toMap().value("id").toString()));   // adds the chorus to Short
        QVERIFY(closed());
        QVERIFY(editor.removeStep(2));
        QVERIFY(pick(1));
        QVERIFY(asked());
        QVERIFY(editor.deleteArrangement(brief));
        QVERIFY(closed());
        QCOMPARE(itemArrangement(0), full);
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
    }
};

QTEST_MAIN(ArrangementsTest)
#include "tst_arrangements.moc"
