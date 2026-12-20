#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Search index for SettingsWindow (#433). Maps user queries (setting names, tab names, and
// plain-language terms) to the matching Settings tab and section so operators can jump straight
// to a setting without hunting across tabs.
class SettingsSearch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Canonical order of Settings tabs, shared with SettingsWindow.qml so search results always
    // name a real tab.
    Q_PROPERTY(QStringList tabs READ tabs CONSTANT)

public:
    explicit SettingsSearch(QObject *parent = nullptr) : QObject(parent) {}

    static QStringList tabNames();
    QStringList tabs() const { return tabNames(); }

    // Returns [{title, tab, description}] matching all whitespace-separated words in `query`,
    // ordered with title/tab matches ahead of description/keyword matches. Empty query returns {}.
    Q_INVOKABLE QVariantList search(const QString &query) const;
};
