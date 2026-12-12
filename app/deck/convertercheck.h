#pragma once

#include "deck/converterfinder.h"

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <optional>

class QJSEngine;
class QQmlEngine;

// Which converter deck import would use (#342, plan 5.7), for QML. search() looks on a worker
// thread, since running `soffice --version` can take seconds, and the properties change when
// it's done.
class ConverterCheck : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY changed)
    // "LibreOffice" or "PowerPoint"; empty when none was found.
    Q_PROPERTY(QString name READ name NOTIFY changed)
    // Empty when it couldn't be read.
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(QString path READ path NOTIFY changed)

public:
    enum Status {
        NotSearched,
        Searching,
        Missing,   // the last search found no converter
        Found,
    };
    Q_ENUM(Status)

    explicit ConverterCheck(visualis::ConverterProbe probe, QObject *parent = nullptr);
    ~ConverterCheck() override;
    static ConverterCheck *create(QQmlEngine *, QJSEngine *);
    // The probe the QML singleton searches with, for tests; nothing for the real system.
    static void setQmlProbe(std::optional<visualis::ConverterProbe> probe);

    Status status() const { return m_status; }
    QString name() const { return m_found.name(); }
    QString version() const { return m_found.version; }
    QString path() const { return m_found.path; }

    // Looks again, so a converter installed since the last search is found. Does nothing while a
    // search is running.
    Q_INVOKABLE void search();

signals:
    void changed();

private:
    std::atomic_bool m_cancel = false;
    visualis::ConverterProbe m_probe;
    visualis::Converter m_found;
    Status m_status = NotSearched;
    // Last, so it's destroyed first: its destructor waits for the search, which still uses this.
    QThreadPool m_pool;
};
