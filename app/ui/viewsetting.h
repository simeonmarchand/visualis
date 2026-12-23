#pragma once

#include <QMetaEnum>
#include <QSettings>
#include <QString>
#include <QTimer>

// Shared by the settings of each pane that has a view picker and a thumbnail size (#410, #575).
// QSettings stores the values, so they belong to this Mac and not to the library.

// The view that a pane shows. E is a Q_ENUM. The view is saved by name, so a person can read the
// settings file and renumbering the enum doesn't change the saved view.
template <typename E>
class ViewSetting
{
public:
    // Reads the saved view. Uses `usual` when no view is saved or E no longer has the saved one.
    ViewSetting(const QString &key, E usual)
        : m_key(key)
        , m_value(usual)
    {
        bool known = false;
        const int value = QMetaEnum::fromType<E>().keyToValue(
            QSettings().value(m_key).toString().toUtf8().constData(), &known);
        if (known)
            m_value = E(value);
    }

    E value() const { return m_value; }
    // Saves the view and returns whether it changed. Ignores a number that isn't in E.
    bool set(E value)
    {
        const char *name = QMetaEnum::fromType<E>().valueToKey(int(value));
        if (value == m_value || !name)
            return false;
        m_value = value;
        QSettings().setValue(m_key, QString::fromLatin1(name));
        return true;
    }

private:
    const QString m_key;
    E m_value;
};

// A grid's minimum tile width in px, clamped to [min, max]. A slider drag sets it many times a second,
// so it's saved only after it stops changing for a moment, or when this object is destroyed.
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
