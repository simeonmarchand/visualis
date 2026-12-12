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

// Check media on a service that isn't open (#466): verifies the media it shows on a worker,
// as the open service's preflight does, and says what it found in one line for the report.
// The open service's badges and banner are the open preflight's, so this never touches them.
class ServiceMediaCheck : public QObject
{
    Q_OBJECT

public:
    explicit ServiceMediaCheck(std::function<visualis::MediaSnapshot()> snapshot, QObject *parent = nullptr);

    // How a file is decoded: probeMedia unless a test says otherwise.
    void setDecode(visualis::MediaDecode decode);
    // Checks `service`, whose slides are `items`, stopping any check in hand without reporting it.
    void check(const visualis::Service &service, const QList<visualis::LiveItem> &items);
    // Stops the check of service `id` (of any service, when null) without reporting it.
    void cancel(const QUuid &id = {});

signals:
    // "Checking…" when a check starts, then what it found.
    void reported(const QString &line);

private:
    void finish();

    MediaPreflight *m_preflight;
    bool m_checking = false;
    QUuid m_id;
    QString m_title;
    QList<visualis::LiveItem> m_items;
    QUuid m_defaultBackground;
};
