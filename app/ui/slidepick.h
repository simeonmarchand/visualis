#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

// The song slide that a DeleteKey pick names (#558). Its slideKey is "" if the pick isn't a song slide.
struct SlidePick
{
    Q_GADGET
    QML_VALUE_TYPE(slidePick)
    Q_PROPERTY(bool inEdit MEMBER inEdit)     // picked in Edit's strip, else in Show
    Q_PROPERTY(QString songId MEMBER songId)  // "" in Edit, where it's the song session's song
    Q_PROPERTY(QString slideKey MEMBER slideKey)

public:
    bool inEdit = false;
    QString songId;
    QString slideKey;

    friend bool operator==(const SlidePick &, const SlidePick &) = default;
};

// Writes and reads the DeleteTarget keys of song slides. The kind passed to DeleteKey::forget is
// "slide" in Edit and "showSlide" in Show.
class SlidePicks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // Each returns "" for a slide with no key, because that slide can't be picked.
    Q_INVOKABLE static QString inEdit(const QString &slideKey);
    Q_INVOKABLE static QString inShow(const QString &songId, const QString &slideKey);
    Q_INVOKABLE static SlidePick read(const QString &pick);
};
