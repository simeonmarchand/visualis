#pragma once

#include "live/prop.h"
#include "media/mediaresolve.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QUrl>

namespace visualis {

// A prop that's up, with what the outputs need to draw it.
struct LiveProp {
    Q_GADGET
    Q_PROPERTY(QString name READ name)
    Q_PROPERTY(bool isPicture READ isPicture)
    Q_PROPERTY(QUrl picture READ pictureUrl)
    Q_PROPERTY(double size READ size)
    Q_PROPERTY(QSize pictureSize MEMBER pictureSize)

public:
    Prop prop;         // without its `extra`, which only the saved list needs
    QString picture;   // the picture's absolute path, or "" for words and for a picture that isn't there
    QSize pictureSize;   // turned as it's shown, or empty when it isn't known

    QString name() const { return prop.name; }
    bool isPicture() const { return prop.kind == PropKind::Picture; }
    double size() const { return prop.size; }
    // A picture that isn't there draws nothing.
    bool drawsSomething() const { return !isPicture() || !picture.isEmpty(); }
    QUrl pictureUrl() const { return picture.isEmpty() ? QUrl() : QUrl::fromLocalFile(picture); }
    bool operator==(const LiveProp &) const = default;
};

// Looks for a picture prop's image. The result is ok only for a still image that exists. Otherwise `message`
// tells the operator why the prop draws nothing.
MediaCheck checkPropPicture(const Prop &prop, const MediaCheckFn &check);
// The prop as the outputs draw it, with its picture's path from `check`.
LiveProp liveProp(Prop prop, const MediaCheckFn &check);

// The props that are up (#376), over every slide on the audience's screen. LiveState owns this but keeps
// it separate from the layers. A slide, an item or a service going live never changes it. Only the
// operator puts a prop up. LiveState::clearAll clears it. Changes emit only its own changed().
//
// It's a list model, so when a prop goes up or comes off, the outputs keep the items of the other
// props. Each row's `live` role is its LiveProp. The first row draws at the bottom.
class PropState : public QAbstractListModel
{
    Q_OBJECT
    // The ids of the props that are up, without braces.
    Q_PROPERTY(QStringList upIds READ upIds NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)

public:
    enum Role { LiveRole = Qt::UserRole + 1 };

    explicit PropState(QObject *parent = nullptr);

    // The library's saved list, which toggle() picks from. The props that are up take its order.
    // It changes nothing else about them, for the reason StageMessageState::setSaved gives.
    void setSaved(const PropList &saved);
    // How to find a picture in the media library when its prop goes up. If this isn't set, no picture is found.
    void setMediaCheck(MediaCheckFn check) { m_check = std::move(check); }
    // Looks again for the pictures that were missing. A picture that was found stays, even when another
    // library opens that doesn't have it.
    void recheckPictures();

    // Puts the prop up, or takes it off if it's up. Returns false and changes nothing for an id that
    // is neither up nor in the list.
    bool toggle(const QUuid &id);
    // Shows the prop. Returns false and changes nothing if it's already shown or isn't in the list.
    bool putUp(const QUuid &id);
    // Returns false if the prop isn't shown.
    bool takeOff(const QUuid &id);
    void clear();
    // The operator edited `prop`. If it's up, the edit reaches the screen.
    void applyEdit(const Prop &prop);
    // Puts the crash journal's props back up, in place of any others.
    void restore(const PropList &props);

    const QList<LiveProp> &live() const { return m_live; }
    // Whether any prop that's up draws something. A prop whose picture is missing doesn't.
    bool drawsSomething() const;
    QStringList upIds() const;
    int count() const { return int(m_live.size()); }

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{LiveRole, "live"}}; }

signals:
    void changed();

private:
    qsizetype rowOf(const QUuid &id) const;
    // The prop's place in the saved list. A prop that isn't in the list comes last.
    qsizetype savedRow(const QUuid &id) const;

    PropList m_saved;
    QList<LiveProp> m_live;
    MediaCheckFn m_check;
};

// Tells the operator that the asset can't be deleted because a prop that's up shows it. Otherwise "".
QString whyPropsUse(const PropState &props, const QUuid &asset);

} // namespace visualis
