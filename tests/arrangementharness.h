#pragma once

#include "operatorharness.h"

#include "library/arrangementeditor.h"
#include "service/servicestore.h"

#include <QSignalSpy>

// Songs, orders and chips for the tests of Show's Arrangements bar.
class ArrangementHarness : public OperatorHarness
{
protected:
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
        visualis::ServiceStore store(*m_songs->library());
        const QString serviceId = m_services->openId();
        std::optional<visualis::Service> service = store.load(QUuid::fromString(serviceId));
        if (!service)
            return {};
        service->items[0].customSequence = order;
        if (!store.save(*service).ok || !m_services->openService(serviceId))
            return {};
        return idOf(service->items[0].id);
    }
};
