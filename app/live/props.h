#pragma once

#include "library/medialibrary.h"
#include "live/propstate.h"
#include "live/savedlistmodel.h"

#include <QPointer>
#include <QVariantMap>

class QJSEngine;
class QQmlEngine;

// The library's saved props (#376). LiveState holds the props that are up, and livestateqml.h passes it
// this list.
//
// QML uses the role names for a prop's fields: propId, name, picture (true for a picture, false for words),
// text, color, bold, fill, media (the picture's asset id), place (0 to 8, by row from the top left) and size.
class Props
#ifdef Q_MOC_RUN
    : public SavedListModel   // see SavedListModelOf
#else
    : public SavedListModelOf<visualis::Prop>
#endif
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int maxNameLength READ maxNameLength CONSTANT)
    Q_PROPERTY(int maxTextLength READ maxTextLength CONSTANT)

public:
    enum Role {
        IdRole = Qt::UserRole + 1, NameRole, PictureRole, TextRole, ColorRole, BoldRole, FillRole, MediaRole, PlaceRole, SizeRole,
        FileRole,      // the picture's file, or empty for words and for a picture that isn't there
        ProblemRole,   // why the picture isn't there, for the operator, or ""
    };

    Props(SongLibrary *songs, MediaLibrary *media, QObject *parent = nullptr);
    static Props *create(QQmlEngine *qml, QJSEngine *);

    const visualis::PropList &props() const { return items(); }
    static int maxNameLength() { return visualis::kMaxPropNameLength; }
    static int maxTextLength() { return visualis::kMaxPropTextLength; }

    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Adds a prop with these fields. Fields left out get their defaults.
    Q_INVOKABLE bool add(const QVariantMap &fields);
    // Changes these fields of the prop. Fields left out keep their values.
    Q_INVOKABLE bool edit(const QString &id, const QVariantMap &fields);
    Q_INVOKABLE bool remove(const QString &id) override;

    // A prop with these fields as it would be drawn, for the dialog's preview. It isn't saved or put up.
    Q_INVOKABLE visualis::LiveProp draft(const QVariantMap &fields) const;
    // {smallest, largest, usual}, for the dialog's size field.
    Q_INVOKABLE static QVariantMap sizes(bool picture);

signals:
    // The operator edited or deleted the prop here. Another library's version of it doesn't count as an edit.
    void propEdited(const visualis::Prop &prop);
    void propRemoved(const QUuid &id);

private:
    // How to find a picture in the open library.
    visualis::MediaCheckFn mediaCheck() const;
    // Reports why the prop can't be saved, and returns false.
    bool usable(const visualis::Prop &prop);

    QPointer<MediaLibrary> m_media;
};
