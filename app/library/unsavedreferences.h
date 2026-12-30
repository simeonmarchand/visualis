#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QUuid>

#include <functional>

namespace visualis {
struct Service;
}

// The references that the operator typed for readings and that weren't saved (#635). Each reading has one
// message, which quotes the last reference typed for it. ServiceList shows these messages separately from its
// report, so an import, a check or a later message can't replace them. A message stays until the operator closes
// it or a reference is saved for its reading. If the reading was live, removing it also removes the message.
class UnsavedReferences : public QObject
{
    Q_OBJECT

public:
    enum class Why { Live, ReadingRemoved, ServiceOpened, LibraryClosed, SaveFailed };

    using QObject::QObject;

    // Whether `service` has `item` as a reading. A re-import can turn a reading into another kind of item that
    // keeps its id.
    static bool hasReading(const visualis::Service &service, const QUuid &item);

    // One line per reading, or "" if there are no messages.
    QString text() const;

    // The Reading tab dropped `typed`, which was typed for `reading`, titled `title`, in `service`.
    void add(const QUuid &service, const QUuid &reading, const QString &title, const QString &typed, Why why);
    // A reference was saved for `reading`.
    void saved(const QUuid &reading);
    // `service` was stored or read again. Some of its readings may be gone.
    void serviceStored(const visualis::Service &service);
    void serviceRemoved(const QUuid &service);
    bool hasLiveReadingOf(const QUuid &service) const;
    void clear();

signals:
    void changed();

private:
    struct Entry {
        QUuid reading;
        QUuid liveIn;   // the reading's service, when the reading was live; otherwise null
        QString message;
    };
    void forget(const std::function<bool(const Entry &)> &gone);

    QList<Entry> m_entries;   // the last typed at the end
};
