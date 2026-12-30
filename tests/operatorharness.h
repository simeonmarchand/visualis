#pragma once

#include "library/libraryworker.h"
#include "library/medialibrary.h"
#include "library/mediaplaylists.h"
#include "library/servicegridmodel.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "media/mediafiles.h"
#include "otherprogram.h"
#include "presentation/presentationstore.h"
#include "quickitems.h"

#include <QBuffer>
#include <QImage>
#include <QMimeData>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSqlError>
#include <QSqlQuery>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <functional>

// A worker's job that waits for `release` or until it's stopped.
inline LibraryWorker::Job waitFor(std::shared_ptr<std::atomic_bool> release = std::make_shared<std::atomic_bool>(false))
{
    return [release = std::move(release)](const std::atomic_bool &stop) {
        QDeadlineTimer deadline(20'000);
        while (!*release && !stop && !deadline.hasExpired())
            QThread::msleep(5);
    };
}

// Shared setup for the tests that drive the app's singletons with no window: a new library per
// test, the engine, the singletons, and helpers to fill the library. A test class derives from
// it, calls QVERIFY(initHarness()) from init(), and calls m_engine.reset() from cleanup().
class LibraryHarness : public QObject
{
protected:
    static constexpr const char *kLyrics =
        "Verse 1\nAmazing grace how sweet the sound\nThat saved a wretch like me\n"
        "I once was lost but now am found\nWas blind but now I see\n\n"
        "Chorus\nMy chains are gone\nI've been set free\n";

    [[nodiscard]] bool initHarness()
    {
        if (!m_dir.isValid())
            return false;
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_live = m_engine->singletonInstance<visualis::LiveState *>("Visualis.Ui", "LiveState");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        return m_songs && m_live && m_services
               && m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries)));
    }

    MediaLibrary *media() const { return m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary"); }

    // Imports `file` into the media library and returns its id. Aborts the run if the import fails.
    QString importFile(const QString &file)
    {
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        if (!media()->importFiles({QUrl::fromLocalFile(file)}) || !finished.wait(10'000))
            qFatal("%s didn't import", qPrintable(file));
        const QString name = QFileInfo(file).fileName();
        for (const QVariant &asset : media()->assets()) {
            if (asset.toMap().value("name").toString() == name)
                return asset.toMap().value("id").toString();
        }
        qFatal("no imported asset %s", qPrintable(name));
    }

    // Writes a synthetic 16:9 still image in one color.
    static void writeImage(const QString &path, const QColor &colour)
    {
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(colour);
        if (!image.save(path))
            qFatal("couldn't write %s", qPrintable(path));
    }

    // Imports a synthetic 16:9 still image named `fileName` into the media library and returns its id.
    QString importStill(const QString &fileName, const QColor &colour = Qt::blue)
    {
        QTemporaryDir in;
        writeImage(in.filePath(fileName), colour);
        return importFile(in.filePath(fileName));
    }

    QStringList makeSongs(const QStringList &names)
    {
        QStringList ids;
        for (const QString &name : names) {
            if (!m_songs->createFromPaste(name, kLyrics))
                qFatal("couldn't create a test song");
            ids << m_songs->selectedId();
        }
        return ids;
    }

    // Stores a presentation titled `title` that no service shows, and returns its id. Removing a deck's
    // item from a service leaves the same state. Each slide is a picture in one color.
    QString storeDeck(const QString &title, int slides = 1)
    {
        using namespace visualis;
        Library &library = *m_songs->library();
        Presentation p;
        p.id = QUuid::createUuid();
        p.title = title;
        QStringList partials;
        for (int i = 0; i < slides; ++i) {
            QImage image(16, 9, QImage::Format_RGB32);
            // Each title and slide gets a different file.
            image.fill(QColor::fromHsv(int((qHash(title) + size_t(i) * 50) % 360), 255, 255));
            QByteArray png;
            QBuffer buffer(&png);
            buffer.open(QIODevice::WriteOnly);
            image.save(&buffer, "PNG");
            const PartialCopy c = writeToPartial(png, library.mediaPath(), QStringLiteral("png"));
            if (!c.ok())
                qFatal("couldn't write a test slide");
            p.slides << PresentationSlide{c.hash, mediaFileFor(c.hash, QStringLiteral("png")), QSize(1920, 1080)};
            partials << c.path;
        }
        Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
        if (!tx.ok() || !PresentationStore(library).publishAndWrite(p, partials).isEmpty() || !tx.commit().isEmpty())
            qFatal("couldn't store the test presentation");
        return p.id.toString(QUuid::WithoutBraces);
    }

    // Opens a new service "Sunday" with Song 1, Song 2, an Offering header, Song 3 and Song 4.
    // Each song has 3 slides. The first song is selected and nothing is live.
    void makeSundayService()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2", "Song 3", "Song 4"});
        if (!m_services->createService("Sunday"))
            qFatal("couldn't create the test service");
        for (int i = 0; i < 4; ++i) {
            if (!m_services->addSong(songs[i]))
                qFatal("couldn't add a test song");
            if (i == 1 && !m_services->addHeader(m_services->openId(), "Offering"))
                qFatal("couldn't add the test header");
        }
        m_services->select(0);
    }

    // Opens the service "Sunday" with a deck of 3 slides, a song of 3 slides and a text. Returns its id.
    QString deckSongAndText()
    {
        const QString song = makeSongs({"Song 1"}).first();
        const QString deck = storeDeck("Announcements", 3);
        if (!m_services->createService("Sunday"))
            qFatal("couldn't create the test service");
        const QString sunday = m_services->openId();
        if (!m_services->addStoredPresentation(sunday, deck) || !m_services->addSong(song)
            || !m_services->addText(sunday, "Welcome", "Good morning"))
            qFatal("couldn't fill the test service");
        return sunday;
    }

    // Returns field `field` of item `index` in the open service, as a string.
    QString itemField(int index, const char *field) const
    {
        return m_services->items().value(index).toMap().value(field).toString();
    }

    // Runs `sql` on a second connection to the library, the way another program writing to it
    // would. Nothing notifies the app of the change.
    void writeOutside(const QString &sql, const QVariantList &values)
    {
        OtherProgram other(m_songs->library()->folder());
        QSqlQuery q(other.database());
        q.prepare(sql);
        for (const QVariant &v : values)
            q.addBindValue(v);
        if (!q.exec() || q.numRowsAffected() < 1)
            qFatal("the outside write failed: %s", qPrintable(q.lastError().text()));
    }

    // The operator browses to another service and back to the open one, which reloads it.
    void reopen()
    {
        const QString id = m_services->openId();
        if (!m_services->createService("Elsewhere") || !m_services->openService(id))
            qFatal("couldn't reopen the service");
    }

    QTemporaryDir m_dir;
    int m_libraries = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    visualis::LiveState *m_live = nullptr;
    ServiceList *m_services = nullptr;
};

// LibraryHarness plus the operator window, with helpers to open the window and to find and click
// its items.
class OperatorHarness : public LibraryHarness
{
protected:
    // Opens the operator window and makes it active, with the library as the test filled it.
    QQuickWindow *activeOperatorWindow()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        return window;
    }

    // Opens the service from makeSundayService and makes the window active.
    QQuickWindow *serviceOperatorWindow()
    {
        makeSundayService();
        return activeOperatorWindow();
    }

    // Presses Return, the right arrow and Esc in the window from serviceOperatorWindow(). Returns whether the
    // keys took an item live, went to its next slide and cleared it.
    [[nodiscard]] bool liveKeysWork(QQuickWindow *window)
    {
        QTest::keyClick(window, Qt::Key_Return);
        const bool tookLive = m_live->hasSlide() && m_live->slideIndex() == 0;
        QTest::keyClick(window, Qt::Key_Right);
        const bool stepped = m_live->slideIndex() == 1;
        QTest::keyClick(window, Qt::Key_Escape);
        const bool cleared = m_live->textCleared();
        if (!tookLive || !stepped || !cleared)
            qWarning() << "Return worked:" << tookLive << "Right worked:" << stepped << "Esc worked:" << cleared;
        return tookLive && stepped && cleared;
    }

    // The operator window with the 3-slide song live at its first slide, focus on nothing.
    QQuickWindow *liveOperatorWindow()
    {
        if (!m_songs->createFromPaste("Amazing Grace", kLyrics))
            qFatal("couldn't create the test song");
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        m_songs->goLive(0);
        return window;
    }

    QQuickWindow *loadOperatorWindow()
    {
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        if (!window || !QTest::qWaitForWindowExposed(window))
            qFatal("operator window didn't open");
        return window;
    }

    static QQuickItem *item(QQuickWindow *window, const QString &name)
    {
        for (int waited = 0; waited < 2000; waited += 20) {
            if (QQuickItem *found = findItem(window->contentItem(), name))
                return found;
            QTest::qWait(20);
        }
        qFatal("no item %s", qPrintable(name));
    }

    // Show mode's slide grid's tile `index`, which is its delegate, once the grid has placed it.
    // Returns nullptr after 2 seconds.
    static QQuickItem *tile(QQuickWindow *window, int index)
    {
        QQuickItem *grid = item(window, "slideGrid");
        for (int waited = 0; waited < 2000; waited += 20) {
            if (QQuickItem *found = placedItem(grid, index))
                return found;
            QTest::qWait(20);
        }
        return nullptr;
    }

    // Item `itemIndex`'s slide `slide` in Show mode's whole-service grid (#156), scrolled into view,
    // in the row the grid shows for it now, else nullptr. Doesn't wait. It asks the grid which row
    // that is, because the grid reuses rows and a reused row can still have the tile's name.
    // `name` is "serviceListRow" or "serviceTextRow" for the list and text views (#410).
    static QQuickItem *shownServiceTile(QQuickWindow *window, int itemIndex, int slide,
                                        const QString &name = QStringLiteral("serviceTile"))
    {
        QQuickItem *grid = item(window, "serviceGrid");
        const auto *model = qobject_cast<ServiceGridModel *>(grid->property("model").value<QObject *>());
        const int row = model ? model->rowOfTile(itemIndex, slide) : -1;   // every tile counts, disabled too (#533)
        const QMetaObject *view = grid->metaObject();
        const int contain = view->enumerator(view->indexOfEnumerator("PositionMode")).keyToValue("Contain");
        QMetaObject::invokeMethod(grid, "showRow", Q_ARG(int, row), Q_ARG(int, contain));
        QQuickItem *rowItem = row >= 0 ? placedItem(grid, row) : nullptr;
        return rowItem ? findItem(rowItem, QStringLiteral("%1%2_%3").arg(name).arg(itemIndex).arg(slide)) : nullptr;
    }

    // Like shownServiceTile, but waits up to 2 seconds for it. Aborts the run if it doesn't show.
    static QQuickItem *serviceTile(QQuickWindow *window, int itemIndex, int slide,
                                   const QString &name = QStringLiteral("serviceTile"))
    {
        for (int waited = 0; waited < 2000; waited += 20) {
            if (QQuickItem *found = shownServiceTile(window, itemIndex, slide, name))
                return found;
            QTest::qWait(20);
        }
        qFatal("no %s %d_%d", qPrintable(name), itemIndex, slide);
    }

    // The item named `name` in a delegate `view` has placed, or that delegate itself. Waits up to
    // 2 seconds for it, then returns nullptr. Scans every placed row, so use placedItem instead
    // when you know the row. This is for names that don't give the row. serviceItem<N> numbers
    // service items, and headers and collapsed groups make that number differ from the list row.
    static QQuickItem *waitForPlacedNamed(QQuickItem *view, const QString &name)
    {
        for (int waited = 0; waited < 2000; waited += 20) {
            const int count = view->property("count").toInt();
            for (int i = 0; i < count; ++i) {
                if (QQuickItem *row = placedItem(view, i); row) {
                    if (QQuickItem *found = findItem(row, name))
                        return found;
                }
            }
            QTest::qWait(20);
        }
        return nullptr;
    }

    static void forEachItem(QQuickItem *root, const std::function<void(QQuickItem *)> &visit)
    {
        visit(root);
        for (QQuickItem *child : root->childItems())
            forEachItem(child, visit);
    }

    static void click(QQuickWindow *window, QQuickItem *item)
    {
        const QPointF centre = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
        QTest::mouseClick(window, Qt::LeftButton, {}, centre.toPoint());
    }

    // Looks up the item named `name` at call time and clicks it. Any wait can rebuild a list row,
    // so a row found before the wait may be gone (#270).
    static void click(QQuickWindow *window, const QString &name) { click(window, item(window, name)); }

    // Presses the key, repeats it `repeats` times as macOS does for a held key, and releases it.
    static void holdKey(QQuickWindow *window, Qt::Key key, int repeats, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QTest::keyPress(window, key, modifiers);
        for (int i = 0; i < repeats; ++i)
            QTest::simulateEvent(window, true, key, modifiers, QString(), /*repeat=*/true, 1);
        QTest::keyRelease(window, key, modifiers);
    }

    // Waits up to 2 seconds until a layout has placed its rows, named `name`0 to `name``count - 1`.
    // Any change to the model rebuilds the rows. Until the layout runs, the rows overlap, so a click
    // meant for one row can hit another.
    [[nodiscard]] static bool waitForRows(QQuickWindow *window, const QString &name, int count)
    {
        return QTest::qWaitFor([&] {
            qreal bottom = 0;
            for (int i = 0; i < count; ++i) {
                const QQuickItem *row = findItem(window->contentItem(), name + QString::number(i));
                if (!row || row->height() <= 0 || row->y() < bottom)
                    return false;
                bottom = row->y() + row->height();
            }
            return true;
        }, 2000);
    }

    // Waits until a layout has placed the report line whose label is named `name` (ReportLine.qml). Until the
    // layout runs, Details… covers the × if the line has both, so a click meant for the × opens the details (#634).
    [[nodiscard]] static bool waitForReportLine(QQuickWindow *window, const QString &name)
    {
        return QTest::qWaitFor([&] {
            const QQuickItem *label = findItem(window->contentItem(), name);
            const QQuickItem *close = findItem(window->contentItem(), name + "Close");
            return label && close && close->isVisible() && label->width() > 0
                   && close->x() >= label->x() + label->width();
        });
    }

    // Opens Settings on its Displays page.
    static QQuickWindow *openDisplaysPage(QQuickWindow *window)
    {
        click(window, item(window, "outputDisplaySettings"));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        if (!QTest::qWaitFor([settings] { return findItem(settings->contentItem(), "displaysPane")->isVisible(); }))
            qFatal("the Displays page didn't open");
        return settings;
    }

    // Picks the entry whose label starts with `label`, as the operator would.
    static void choose(QQuickItem *picker, const QString &label)
    {
        const int count = picker->property("count").toInt();
        for (int i = 0; i < count; ++i) {
            QString text;
            QMetaObject::invokeMethod(picker, "textAt", Q_RETURN_ARG(QString, text), Q_ARG(int, i));
            if (text.startsWith(label)) {
                picker->setProperty("currentIndex", i);
                QVERIFY(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, i)));
                return;
            }
        }
        QFAIL(qPrintable("no entry " + label));
    }

    static bool dialogOpen(QQuickWindow *window) { return window->property("dialogOpen").toBool(); }

    // Opens the menu of row `row` in a rail list of `count` rows named `list`<N>, such as
    // "stageTimer", and clicks its item `name`.
    [[nodiscard]] static bool pickFromRowMenu(QQuickWindow *window, const QString &list, int count, int row,
                                              const QString &name)
    {
        if (!waitForRows(window, list, count))
            return false;
        click(window, QStringLiteral("%1More%2").arg(list).arg(row));
        if (!QTest::qWaitFor([&] { return dialogOpen(window); }))
            return false;
        click(window, name);
        return QTest::qWaitFor([&] {
            auto *menu = window->findChild<QObject *>(list + "Menu");
            return !menu || !menu->property("visible").toBool();
        });
    }

    // Clicks item `index`'s row in the sidebar, as the operator does to pick it.
    [[nodiscard]] bool pickRow(QQuickWindow *window, int index)
    {
        // Avoids a double-click with the test's last click there, because a double-click doesn't
        // select.
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        // The row is looked up after the wait. The sidebar rebuilds its rows whenever they
        // change, so a row found before the wait could be deleted by now (#268).
        QQuickItem *list = item(window, "serviceItems");
        QQuickItem *row = waitForPlacedNamed(list, QStringLiteral("serviceItem%1").arg(index));
        if (!row)
            return false;
        // Scrolls the row into view, however tall the list is. A menu bar drawn in the window takes
        // up some of the height.
        const QRectF inList = row->mapRectToItem(list, QRectF(0, 0, row->width(), row->height()));
        if (const qreal below = inList.bottom() - list->height(); below > 0)
            list->setProperty("contentY", list->property("contentY").toReal() + below);
        else if (inList.top() < 0)
            list->setProperty("contentY", list->property("contentY").toReal() + inList.top());
        click(window, row);
        return QTest::qWaitFor([&] { return m_services->selectedIndex() == index && m_services->inGrid(); }, 2000);
    }

    // Opens `popup` over the live 3-slide song at slide 0, using liveOperatorWindow. Checks that
    // the popup blocks Main's output keys: Space, Right, PgDown, C and B do nothing, Esc closes
    // the popup without clearing the screen, and the keys work again after the popup closes.
    // Returns the failure message, or an empty string.
    [[nodiscard]] QString popupHoldsTheKeys(QQuickWindow *window, QObject *popup)
    {
        if (!QMetaObject::invokeMethod(popup, "open"))
            return QStringLiteral("couldn't call open()");
        if (!QTest::qWaitFor([popup] { return popup->property("opened").toBool(); }))
            return QStringLiteral("it didn't open");
        for (Qt::Key key : {Qt::Key_Space, Qt::Key_Right, Qt::Key_PageDown, Qt::Key_C, Qt::Key_B})
            QTest::keyClick(window, key);
        if (m_live->slideIndex() != 0)
            return QStringLiteral("a key moved the slide");
        if (m_live->textCleared() || m_live->backgroundCleared())
            return QStringLiteral("C or B cleared the screen");
        QTest::keyClick(window, Qt::Key_Escape);
        if (!QTest::qWaitFor([popup] { return !popup->property("visible").toBool(); }))
            return QStringLiteral("Esc didn't close it");
        if (m_live->textCleared())
            return QStringLiteral("Esc cleared the text");
        QTest::keyClick(window, Qt::Key_Space);
        if (m_live->slideIndex() != 1)
            return QStringLiteral("Space didn't move the slide once it closed");
        QTest::keyClick(window, Qt::Key_Left);
        if (m_live->slideIndex() != 0)
            return QStringLiteral("Left didn't move the slide once it closed");
        return {};
    }

    // Picks `text` in `combo` with the mouse: opens its popup and clicks the row. False if a
    // step didn't happen; the popup must close and the pick take.
    [[nodiscard]] static bool pickWithMouse(QQuickWindow *window, QQuickItem *combo, const QString &text)
    {
        auto *popup = combo->property("popup").value<QObject *>();
        click(window, combo);
        if (!popup || !QTest::qWaitFor([popup] { return popup->property("opened").toBool(); }))
            return false;
        QQuickItem *row = nullptr;
        if (!QTest::qWaitFor([&] {
                return (row = findRow(popup->property("contentItem").value<QQuickItem *>(), text)) != nullptr;
            }))
            return false;
        click(window, row);
        return QTest::qWaitFor([&] {
            return !popup->property("visible").toBool() && combo->property("currentText").toString() == text;
        });
    }

    // A popup row (VComboBox's delegate) showing `text`.
    static QQuickItem *findRow(QQuickItem *item, const QString &text)
    {
        if (!item)
            return nullptr;
        if (item->property("labelText").toString() == text && item->isVisible())
            return item;
        for (QQuickItem *child : item->childItems()) {
            if (QQuickItem *found = findRow(child, text))
                return found;
        }
        return nullptr;
    }

    // Returns whether the item named `name` exists and is visible now.
    static bool shown(QQuickWindow *window, const QString &name)
    {
        QQuickItem *row = findItem(window->contentItem(), name);
        return row && row->isVisible();
    }

    // Shows the Services tab's list (#263), leaving a service's items if they're shown.
    static void showServiceList(QQuickWindow *window)
    {
        if (shown(window, "serviceRows"))
            return;
        if (!shown(window, "drillBack"))
            click(window, item(window, "servicesTab"));
        if (shown(window, "drillBack"))
            click(window, item(window, "drillBack"));
        if (!QTest::qWaitFor([&] { return shown(window, "serviceRows"); }))
            qFatal("the services list didn't show");
    }

    // Returns the services list's row for service `id`, showing the list first. Fails if the
    // row doesn't appear within 2 seconds.
    static QQuickItem *serviceRow(QQuickWindow *window, const QString &id)
    {
        showServiceList(window);
        for (int waited = 0; waited < 2000; waited += 20) {
            if (QQuickItem *row = findServiceRow(window, id))
                return row;
            QTest::qWait(20);
        }
        qFatal("no service row for %s", qPrintable(id));
    }

    // Returns the services list's row for service `id` without showing the list or waiting,
    // or null when there is none.
    static QQuickItem *findServiceRow(QQuickWindow *window, const QString &id)
    {
        for (int i = 0;; ++i) {
            QQuickItem *row = findItem(window->contentItem(), QStringLiteral("serviceRow%1").arg(i));
            if (!row || row->property("serviceId").toString() == id)
                return row;
        }
    }

    // Drags `from` over the Services tab, waits for the open service to show, and moves on to
    // `end` in scene coordinates. The mouse button stays down. Returns whether the tab opened.
    // Check the result only after the release, so a failure does not leave the button down.
    [[nodiscard]] static bool carryViaServicesTab(QQuickWindow *window, QQuickItem *from, QPoint end)
    {
        QQuickItem *tab = item(window, "servicesTab");
        const QPoint start = from->mapToScene(QPointF(from->width() / 2, from->height() / 2)).toPoint();
        const QPoint over = tab->mapToScene(QPointF(tab->width() / 2, tab->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        for (int step = 1; step <= 10; ++step)
            QTest::mouseMove(window, start + (over - start) * step / 10);
        const bool sprangOpen = QTest::qWaitFor([&] {
            QQuickItem *items = findItem(window->contentItem(), "serviceItems");
            return items && items->isVisible();
        });
        for (int step = 1; step <= 10; ++step)
            QTest::mouseMove(window, over + (end - over) * step / 10);
        return sprangOpen;
    }

    // Drags `from` over the Services tab, waits for the open service to show, and drops at
    // `end` in scene coordinates.
    static void dragViaServicesTab(QQuickWindow *window, QQuickItem *from, QPoint end)
    {
        const bool sprangOpen = carryViaServicesTab(window, from, end);
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
        QVERIFY2(sprangOpen, "the Services tab didn't spring open");
    }

    // Drags the first media tile from the Media tab over the Services tab, which switches to
    // the open service (#263), then drops it at `end`, in scene coordinates.
    static void dragMediaTile(QQuickWindow *window, QPoint end)
    {
        click(window, item(window, "mediaTab"));
        dragViaServicesTab(window, item(window, "mediaTile0"), end);
    }

    // Drags `file` in from Finder and drops it at `at` in the window. Returns whether the window took it.
    static bool dropFile(QQuickWindow *window, const QPoint &at, const QUrl &file)
    {
        QMimeData mime;
        mime.setUrls({file});
        QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &enter);
        if (!enter.isAccepted())
            return false;
        QDragMoveEvent move(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &move);
        if (!move.isAccepted()) {
            QDragLeaveEvent leave;
            QCoreApplication::sendEvent(window, &leave);
            return false;
        }
        QDropEvent drop(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &drop);
        return drop.isAccepted();
    }

    // Imports a one-color image as `title` and returns its asset id. Each call uses a new color,
    // because the media library stores files with the same content only once.
    QString importImage(const QString &title)
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QTemporaryDir in;
        const QString file = in.filePath(title + ".png");
        writeImage(file, QColor::fromHsv((media->assets().size() * 47) % 360, 255, 255));
        QSignalSpy finished(media, &MediaLibrary::importFinished);
        if (!media->importFiles({QUrl::fromLocalFile(file)}) || !finished.wait(10'000))
            qFatal("the test image didn't import");
        for (const QVariant &a : media->assets())
            if (a.toMap().value("name").toString() == title + ".png")
                return a.toMap().value("id").toString();
        qFatal("no imported asset %s", qPrintable(title));
    }

    // Shows the Media tab and returns its tile for asset `id`. Fails when there is no tile within 2 s.
    // It waits because the grid can create its delegates a frame after the tab shows.
    static QQuickItem *mediaTile(QQuickWindow *window, const QString &id)
    {
        click(window, item(window, "mediaTab"));
        for (int waited = 0; waited < 2000; waited += 20) {
            if (QQuickItem *tile = findMediaTile(window, id))
                return tile;
            QTest::qWait(20);
        }
        qFatal("no media tile for %s", qPrintable(id));
    }

    // Returns the Media tab's tile for asset `id` without waiting, or null when there is none.
    static QQuickItem *findMediaTile(QQuickWindow *window, const QString &id)
    {
        for (int i = 0;; ++i) {
            QQuickItem *tile = findItem(window->contentItem(), QStringLiteral("mediaTile%1").arg(i));
            if (!tile || tile->property("modelData").toMap().value("id").toString() == id)
                return tile;
        }
    }

    static void rightClick(QQuickWindow *window, QQuickItem *item)
    {
        const QPointF centre = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
        QTest::mouseClick(window, Qt::RightButton, {}, centre.toPoint());
    }

    static QPoint centre(const QQuickItem *item)
    {
        return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    }

    // When VISUALIS_SNAPSHOT_DIR is set, saves a picture of the window there for a person to check.
    static void snapshot(QQuickWindow *window, const QString &name)
    {
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            window->grabWindow().save(dir + u'/' + name + ".png");
    }

    MediaPlaylists *playlists() const
    {
        return m_engine->singletonInstance<MediaPlaylists *>("Visualis.Ui", "MediaPlaylists");
    }

    // Shows the Media tab with this playlist open.
    static void openPlaylist(QQuickWindow *window, const QString &id)
    {
        click(window, item(window, "mediaTab"));
        item(window, "mediaPlaylistButton")->setProperty("playlistId", id);
    }
};
