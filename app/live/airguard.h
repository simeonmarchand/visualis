#pragma once

#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

// The arrangement that Song::playOrder plays for `id`, or null if the song has none.
QUuid arrangementPlayed(const visualis::Song &song, const QUuid &id);
// The groups of a play order, for the `groupIds` in an editor's list of arrangements.
QStringList stepGroupIds(const QList<QUuid> &order);

// The id of the live media item while its own file is up, even under black or the logo, or "" (#622).
QString mediaItemOnAir(const visualis::LiveState &live);

// The song slide on air now, or nothing. A slide is on air while its text, its lower third or its background
// is up on any output. An empty text layer or lower third also counts until it's cleared (#597). For a blank
// step, only that layer counts (#595). A slide under black or the logo is still on air, because it shows again
// when they are turned off. A cleared slide isn't on air, although the stage still shows it dimmed (#580).
//
// Each function says whether an edit would change what's on air.
struct OnAir
{
    Q_GADGET
    QML_VALUE_TYPE(onAir)
    // The slide's first line, or its song's title if it has no text.
    Q_PROPERTY(QString name MEMBER name)
    // Whether the song stores no slide for it. An example is a Planning Center "Intro" that the song has no group for.
    Q_PROPERTY(bool blankStep MEMBER blankStep)

public:
    static OnAir of(visualis::LiveState *live);

    // For Delete and Cut. Removing an earlier slide of the live group renumbers the live slide (#514).
    Q_INVOKABLE bool removing(const QString &songId, const QString &slideKey) const;
    // For Paste and Duplicate, which insert a slide after this one (#530).
    Q_INVOKABLE bool insertingAfter(const QString &songId, const QString &slideKey) const;
    // `slides` has a list of slide keys per song id, as ShowSelection.keysBySong() returns them (#567).
    Q_INVOKABLE bool disabling(const QVariantMap &slides) const;
    Q_INVOKABLE bool removingGroup(const QString &songId, const QString &groupId) const;
    // For removing one step of a group from arrangement `arrangementId` ("" if the song has none). This changes
    // what's on air if it leaves the live arrangement with no step of the live group. `sequence` is the order
    // being edited, and each step needs its `groupId`. `arrangements` has the edited song's arrangements. Each
    // arrangement needs its `id` and `isDefault`. Pass both as SongEditor or ArrangementEditor lists them.
    //
    // The live copy of the song can be older than the edited one, and it catches up later. If it isn't clear
    // whether the arrangement is the live one, this returns true. A question too many is better than a slide
    // that disappears.
    Q_INVOKABLE bool removingStep(const QString &songId, const QString &arrangementId, const QString &groupId,
                                  const QVariantList &sequence, const QVariantList &arrangements) const;
    // Checks an edit to the Planning Center order of service item `itemId`. `groupIds` are the groups left in the
    // order, including the groups of its blank steps (#596). Their position doesn't matter. An arrangement can't hold
    // a blank step, so leave those groups out if the edit turns the order into an arrangement.
    // Also for an edit to a named arrangement that lost all its steps. The live copy keeps the old slide until then.
    Q_INVOKABLE bool changingItemOrder(const QString &itemId, const QStringList &groupIds) const;
    // For making `arrangementId` the song's default (#591). This takes the live slide off the screen if the live
    // item then plays another arrangement that has no step of the live group. A service item changes at once. A
    // song taken live from the library changes when its live copy catches up. `arrangements` is the same list that
    // removingStep takes, but each arrangement also needs its `groupIds`. This returns false if the arrangement
    // isn't in the list any more.
    Q_INVOKABLE bool changingDefault(const QString &songId, const QString &arrangementId,
                                     const QVariantList &arrangements) const;
    // The same for picking entry `entryId` of ArrangementEditor::arrangements for service item `itemId`. Picking the
    // editor's active entry can change what's on air too. If another program changed the item or the arrangement
    // while the item was live, the live copy is older, and the pick usually replaces it. The live copy stays
    // only if ServiceList keeps it (#176) and the pick doesn't change the stored item. AirGuard can't see that, so
    // this can ask when nothing would change.
    Q_INVOKABLE bool changingItemArrangement(const QString &itemId, const QString &entryId,
                                             const QVariantList &arrangements) const;
    // For Undo and Redo in Edit, which can change anything in the song (#594). `before` and `after` are the song
    // before and after the step. This returns true if the live item would then play without the live slide, or if
    // another slide of its group would take its place. It returns false if only the slide's words or look change.
    // A song taken live from the library changes when its live copy catches up.
    bool changingSong(const visualis::Song &before, const visualis::Song &after) const;

    QPointer<visualis::LiveState> live;   // null when no song slide is on air
    QString songId;
    QString slideKey;
    QString name;
    bool blankStep = false;

    friend bool operator==(const OnAir &, const OnAir &) = default;
};

// Whether an edit would change what's on air (#514, #530, #558, #567, #580, #594, #595). Edit, Show's Arrangements
// bar, Undo and Redo ask before such an edit. Show's menus and the Edit menu's slide commands refuse it.
class AirGuard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Call the functions on this property, as in `AirGuard.onAir.removing(songId, slideKey)`. A binding then
    // updates when the slide on air changes.
    Q_PROPERTY(OnAir onAir READ onAir NOTIFY changed)
    // The value of mediaItemOnAir(). OnAir covers only song slides.
    Q_PROPERTY(QString mediaItem READ mediaItem NOTIFY changed)

public:
    explicit AirGuard(visualis::LiveState *live, QObject *parent = nullptr);
    static AirGuard *create(QQmlEngine *qml, QJSEngine *);

    OnAir onAir() const { return m_onAir; }
    QString mediaItem() const { return m_mediaItem; }

signals:
    void changed();

private:
    void update();

    QPointer<visualis::LiveState> m_live;
    OnAir m_onAir;
    QString m_mediaItem;
};
