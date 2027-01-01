#pragma once

#include "library/libraryworker.h"
#include "live/songusagereport.h"

#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// File > Song Usage Report… (#378) lists the songs shown in a range of days, for a church that
// reports them to CCLI. The operator can remove an entry, such as one from a rehearsal, and save the
// list as a CSV file. The app doesn't send the list anywhere.
class SongUsageReport : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The first and last day, both included, as "2026-12-20".
    Q_PROPERTY(QString from READ from NOTIFY changed)
    Q_PROPERTY(QString to READ to NOTIFY changed)
    // One row per song, sorted by title: {songId, title, authors, ccliNumber, uses, dates, entries}.
    // ccliNumber is empty when the operator has to look it up. entries has {id, text, inService} for
    // each use.
    Q_PROPERTY(QVariantList songs READ songs NOTIFY changed)
    // Such as "12 songs, used 30 times. 2 have no CCLI number."
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    // The reason the last action failed. Empty if it succeeded.
    Q_PROPERTY(QString problem READ problem NOTIFY messageChanged)
    // Says where the last CSV file was saved. It's cleared when the report changes.
    Q_PROPERTY(QString saved READ saved NOTIFY messageChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY messageChanged)

public:
    explicit SongUsageReport(SongLibrary *songs, QObject *parent = nullptr);
    static SongUsageReport *create(QQmlEngine *qml, QJSEngine *);
    static constexpr int kMonths = 6;

    // Shows the last kMonths months. The report reads nothing from the library before the first call.
    Q_INVOKABLE void reset();
    // Returns false when a day can't be read or `from` is after `to`. It then changes nothing and
    // puts the reason in `problem`.
    Q_INVOKABLE bool setRange(const QString &from, const QString &to);
    // Removes the entry from the library permanently.
    Q_INVOKABLE bool remove(const QString &entryId);
    // Writes the songs shown now to `file` in the background. Returns false when it can't start.
    Q_INVOKABLE bool saveCsv(const QUrl &file);
    // Returns a song's title, authors, CCLI number and count for the clipboard (#573), separated by tabs. Returns ""
    // if there is no such row.
    Q_INVOKABLE QString rowText(int row) const;
    // Returns every song in the order shown, one per line.
    Q_INVOKABLE QString allText() const;
    // A file name for the range shown, such as "Song usage 2026-06-20 to 2026-12-20.csv".
    Q_INVOKABLE QString suggestedFileName() const;

    QString from() const { return m_from.toString(Qt::ISODate); }
    QString to() const { return m_to.toString(Qt::ISODate); }
    QVariantList songs() const { return m_songList; }
    QString summary() const;
    QString problem() const { return m_problem; }
    QString saved() const { return m_saved; }
    bool saving() const { return m_worker != nullptr; }

signals:
    void changed();
    void messageChanged();

private:
    void load();
    void setMessage(const QString &problem, const QString &saved = {});

    QPointer<SongLibrary> m_songs;
    QDate m_from;
    QDate m_to;
    QList<visualis::SongUsageRow> m_rows;
    QVariantList m_songList;   // m_rows for QML, made once per load()
    QString m_problem;
    QString m_saved;
    std::unique_ptr<LibraryWorker> m_worker;   // writing the CSV; null when none
};
