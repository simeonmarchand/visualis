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
// The group of each step, for the `groupIds` of an editor's list of arrangements.
QStringList stepGroupIds(const visualis::Arrangement &arrangement);

// The song slide on air now, or nothing. A slide is on air while its text, its lower third or its background
// is up on any output. It is still on air under black or the logo, because it comes back when they are turned
// off. A cleared slide isn't on air, although the stage still shows it, dimmed (#580).
//
// Each function says whether an edit would change what's on air.
struct OnAir
{
    Q_GADGET
    QML_VALUE_TYPE(onAir)
    // The slide's first line, or its song's title if it has no text.
    Q_PROPERTY(QString name MEMBER name)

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
    // The same for the Planning Center order of service item `itemId`, which only that item plays.
    Q_INVOKABLE bool removingItemStep(const QString &songId, const QString &itemId, const QString &groupId,
                                      const QVariantList &sequence) const;
    // For making `arrangementId` the song's default (#591). This changes what's on air if the live item then
    // plays another arrangement and that one has no step of the live group. A service item changes at once, and a
    // song taken live from the library changes when its live copy catches up. `arrangements` is the list for
    // removingStep, and each arrangement also needs its `groupIds`.
    Q_INVOKABLE bool changingDefault(const QString &songId, const QString &arrangementId,
                                     const QVariantList &arrangements) const;
    // The same for picking the arrangement that service item `itemId` plays. An `arrangementId` that isn't in the
    // list makes the item follow the song's default. The arrangement replaces the item's Planning Center order.
    Q_INVOKABLE bool changingItemArrangement(const QString &itemId, const QString &arrangementId,
                                             const QVariantList &arrangements) const;

    QPointer<visualis::LiveState> live;   // null when no song slide is on air
    QString songId;
    QString slideKey;
    QString name;

    friend bool operator==(const OnAir &, const OnAir &) = default;
};

// Whether an edit would change what's on air (#514, #530, #558, #567, #580). Edit and Show's Arrangements bar
// ask before such an edit. Show's menus and the Edit menu's keys refuse it.
class AirGuard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Call the functions on this property, as in `AirGuard.onAir.removing(songId, slideKey)`. A binding then
    // updates when the slide on air changes.
    Q_PROPERTY(OnAir onAir READ onAir NOTIFY changed)

public:
    explicit AirGuard(visualis::LiveState *live, QObject *parent = nullptr);
    static AirGuard *create(QQmlEngine *qml, QJSEngine *);

    OnAir onAir() const { return m_onAir; }

signals:
    void changed();

private:
    void update();

    QPointer<visualis::LiveState> m_live;
    OnAir m_onAir;
};
