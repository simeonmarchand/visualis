#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

// Puts text that isn't in a text field on the clipboard, such as a banner's message (#573).
class Clipboard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    Q_INVOKABLE static void copy(const QString &text);
};
