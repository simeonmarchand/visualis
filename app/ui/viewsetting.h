#pragma once

#include <QMetaEnum>
#include <QSettings>
#include <QString>
#include <QTimer>

// What the settings of a pane with a view picker and a thumbnail size share (#410, #575). They live
// in QSettings, so they belong to this Mac and not to the library.

// Reads a Q_ENUM value that saveEnum saved, or `fallback` when there is none that E still has.
template <typename E>
E savedEnum(const QString &key, E fallback)
{
    bool known = false;
    const int value = QMetaEnum::fromType<E>().keyToValue(
        QSettings().value(key).toString().toUtf8().constData(), &known);
    return known ? E(value) : fallback;
}

// Saves a Q_ENUM value by name, so a person can read the settings file and renumbering the enum
// doesn't change what's saved. Returns false, and saves nothing, for a number that isn't in E.
template <typename E>
bool saveEnum(const QString &key, E value)
{
    const char *name = QMetaEnum::fromType<E>().valueToKey(int(value));
    if (!name)
        return false;
    QSettings().setValue(key, QString::fromLatin1(name));
    return true;
}

// A grid's minimum tile width in px, held to [min, max]. A slider drag sets it many times a second,
// so it's saved only after it stops changing for a moment, or when this is destroyed.
class TileWidthSetting
{
public:
    TileWidthSetting(const QString &key, int min, int max, int usual);
    ~TileWidthSetting();
    Q_DISABLE_COPY_MOVE(TileWidthSetting)

    int value() const { return m_value; }
    // Returns whether the width changed.
    bool set(int width);

private:
    void save();

    const QString m_key;
    const int m_min;
    const int m_max;
    int m_value;
    QTimer m_saveSoon;
};
