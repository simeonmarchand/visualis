#pragma once

#include "library/libraryworker.h"
#include "scripture/biblefile.h"
#include "scripture/bundledsource.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

class BibleLibrary;
class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class StagedBibles;
}

// Installs a Bible translation from a file the operator downloaded, and removes one (#418), from
// Settings > Bibles. read() reads the file, and the dialog then asks for the name and why the
// church may use it. install() writes the text. Both work on a LibraryWorker, and only the last
// step, which swaps the new text in, runs on the GUI thread. Until then nothing has changed, so
// cancelling at any time leaves the library as it was.
class BibleInstaller : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY changed)
    // The file read last, its books and verses ("27 of the 66 books, 7,957 verses"), and the
    // copyright page that came with it, or empty.
    Q_PROPERTY(QString fileName READ fileName NOTIFY changed)
    Q_PROPERTY(QString found READ found NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    // Tells the operator how the last action ended, and whether it failed.
    Q_PROPERTY(QString report READ report NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)

public:
    enum class Status {
        Idle,
        Reading,
        Ready,        // the file is read, and install() can start
        Installing,
        Removing,
    };
    Q_ENUM(Status)

    BibleInstaller(SongLibrary *songs, BibleLibrary *bibles, QObject *parent = nullptr);
    ~BibleInstaller() override;
    static BibleInstaller *create(QQmlEngine *qml, QJSEngine *);

    // Reads `file`. Returns false when no library is open or an install or removal runs. Ends at
    // Ready, or at Idle with a report.
    Q_INVOKABLE bool read(const QUrl &file);
    // Why the file can't be installed as this, for the operator; empty when it can.
    Q_INVOKABLE QString problem(const QString &abbrev, const QString &name, const QString &licenseBasis,
                                const QString &attribution) const;
    // The name of the installed translation that installing `abbrev` replaces, or empty.
    Q_INVOKABLE QString replaces(const QString &abbrev) const;
    // Installs the file that was read. Ends at Idle, or at Ready with a report when it failed, so
    // the operator can try again.
    Q_INVOKABLE bool install(const QString &abbrev, const QString &name, const QString &licenseBasis,
                             const QString &attribution);
    // The titles of the services with a reading that chose `abbrev`; undefined when the library
    // couldn't be read.
    Q_INVOKABLE QVariant usedBy(const QString &abbrev) const;
    Q_INVOKABLE bool remove(const QString &abbrev);
    // Stops reading or installing, and forgets the file and why it failed. A removal goes on.
    Q_INVOKABLE void cancel();

    Status status() const { return m_status; }
    QString fileName() const { return m_fileName; }
    QString found() const;
    QString notice() const { return m_file ? m_file->notice : QString(); }
    QString report() const { return m_report; }
    bool failed() const { return m_failed; }

    // Tests set this. It runs on the worker thread before each job.
    void setBeforeJob(LibraryWorker::Job before) { m_before = std::move(before); }

signals:
    void changed();

private:
    void start(Status status, LibraryWorker::Job job, std::function<void()> done);
    void startReading(const QUrl &file);
    void commit(visualis::StagedBibles &staged, const QString &success, Status afterFailure);
    void end(Status status, const QString &report, bool failed);
    visualis::BundledTranslation translation(const QString &abbrev, const QString &name, const QString &licenseBasis,
                                             const QString &attribution) const;

    QPointer<SongLibrary> m_songs;
    QPointer<BibleLibrary> m_bibles;
    std::unique_ptr<LibraryWorker> m_worker;
    QUrl m_next;   // to read once a cancelled job has ended
    Status m_status = Status::Idle;
    QString m_fileName;
    std::shared_ptr<const visualis::BibleFile> m_file;
    QString m_report;
    bool m_failed = false;
    LibraryWorker::Job m_before;
};
