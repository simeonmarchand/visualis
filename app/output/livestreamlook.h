#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

// How the livestream output looks (#386, plan 5.5). It draws a solid key color for chroma keying,
// or black, with or without the live slide's text over it. The operator sets it on the Displays
// tab of Settings, and it is kept from one launch to the next.
class LivestreamLook : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // True draws `keyColor` behind the text, and false draws black.
    Q_PROPERTY(bool keyed READ keyed WRITE setKeyed NOTIFY changed)
    // A "#RRGGBB" string. It is kept while the background is black, for the next time it's keyed.
    Q_PROPERTY(QString keyColor READ keyColor WRITE setKeyColor NOTIFY changed)
    Q_PROPERTY(bool showsLyrics READ showsLyrics WRITE setShowsLyrics NOTIFY changed)
    // What the output draws behind the text, as "#RRGGBB".
    Q_PROPERTY(QString backgroundColor READ backgroundColor NOTIFY changed)

public:
    explicit LivestreamLook(QObject *parent = nullptr);

    bool keyed() const { return m_keyed; }
    QString keyColor() const { return m_keyColor; }
    bool showsLyrics() const { return m_showsLyrics; }
    QString backgroundColor() const;

    void setKeyed(bool keyed);
    // Refuses and logs anything but "#rrggbb", in upper or lower case.
    void setKeyColor(const QString &color);
    void setShowsLyrics(bool shows);

signals:
    void changed();

private:
    bool m_keyed = false;
    QString m_keyColor;
    bool m_showsLyrics = true;
};
