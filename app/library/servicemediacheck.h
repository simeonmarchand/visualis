#pragma once

#include "live/liveitem.h"
#include "media/mediaresolve.h"
#include "service/service.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QUuid>

#include <functional>

class MediaPreflight;

// Check media on a service that isn't open (#466). It verifies the service's media on a
// worker, as the open service's preflight does, and writes a one-line result for the report.
// The open service's badges and banner belong to the open preflight, so this class never
// changes them.
class ServiceMediaCheck : public QObject
{
    Q_OBJECT

public:
    explicit ServiceMediaCheck(std::function<visualis::MediaSnapshot()> snapshot, QObject *parent = nullptr);

    // Sets how a file is decoded. It is probeMedia unless a test replaces it.
    void setDecode(visualis::MediaDecode decode);
    // Checks `service`, whose slides are `items`. It first stops any check in progress
    // without reporting it.
    void check(const visualis::Service &service, const QList<visualis::LiveItem> &items);
    // Stops the check of service `id` without reporting what it found, and clears the
    // "Checking…" line. A null `id` stops the check of any service.
    void cancel(const QUuid &id = {});
    bool checking() const { return m_checking; }

    // The report's lines for a check of the service titled `title`, also for the open service:
    // while it runs, and once it found `found` (preflightSummary, "" when nothing's wrong).
    static QString checkingLine(const QString &title);
    static QString resultLine(const QString &title, const QString &found);

signals:
    // Emits "Checking…" when a check starts, then the result.
    void reported(const QString &line);

private:
    void finish();

    MediaPreflight *m_preflight;
    bool m_checking = false;
    QUuid m_id;
    QString m_title;
    QList<visualis::LiveItem> m_items;
    visualis::BackgroundRef m_defaultBackground;
};
