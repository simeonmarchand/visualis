#pragma once

#include "library/libraryworker.h"
#include "scripture/biblefile.h"
#include "scripture/bundledsource.h"
#include "scripture/installedbibles.h"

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

// Installs a Bible translation from a file the operator downloaded, and removes one (#418), from
// Settings > Bibles. read() reads the file, and the dialog then asks for the name and why the
// church may use it. install() writes the text. Both work on a LibraryWorker. Only the last step,
// which swaps the new text in, runs on the GUI thread. Nothing changes before that step, so
// cancelling before it leaves the library as it was.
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
    Q_PROPERTY(int maxAbbreviationLength READ maxAbbreviationLength CONSTANT)
    Q_PROPERTY(int maxNameLength READ maxNameLength CONSTANT)
    Q_PROPERTY(int maxAttributionLength READ maxAttributionLength CONSTANT)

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

    // Reads `file`. Returns false when no library is open or when an install or removal is running.
    // Ends at Ready, or at Idle with a report.
    Q_INVOKABLE bool read(const QUrl &file);
    // Tells the operator why the file can't be installed with these details. Empty when it can.
    Q_INVOKABLE QString problem(const QString &abbrev, const QString &name, const QString &licenseBasis,
                                const QString &attribution) const;
    // The name of the installed translation that installing `abbrev` replaces, or empty.
    Q_INVOKABLE QString replaces(const QString &abbrev) const;
    // Installs the file that was read. Ends at Idle. If it fails, it ends at Ready with a report, so
    // the operator can try again.
    Q_INVOKABLE bool install(const QString &abbrev, const QString &name, const QString &licenseBasis,
                             const QString &attribution);
    // The titles of the services with a reading that chose `abbrev`. Undefined when the library
    // couldn't be read.
    Q_INVOKABLE QVariant usedBy(const QString &abbrev) const;
    Q_INVOKABLE bool remove(const QString &abbrev);
    // Stops reading or installing, and clears the file and why it failed. It doesn't stop a removal.
    Q_INVOKABLE void cancel();

    Status status() const { return m_status; }
    QString fileName() const { return m_fileName; }
    QString found() const;
    QString notice() const { return m_file ? m_file->notice : QString(); }
    QString report() const { return m_report; }
    bool failed() const { return m_failed; }
    static int maxAbbreviationLength() { return visualis::kMaxAbbreviationLength; }
    static int maxNameLength() { return visualis::kMaxTranslationNameLength; }
    static int maxAttributionLength() { return visualis::kMaxAttributionLength; }

    // Tests set this. It runs on the worker thread before each job.
    void setBeforeJob(LibraryWorker::Job before) { m_before = std::move(before); }

signals:
    void changed();

private:
    // Runs `job` on the worker, then `done` on this thread. If a stopped job hasn't ended yet, the
    // new one waits for it.
    void start(Status status, LibraryWorker::Job job, std::function<void(bool stopped)> done);
    void launch(LibraryWorker::Job job, std::function<void(bool stopped)> done);
    // Stops the running job and drops the waiting one.
    void stop();
    // Runs `stage` on the worker and commits the result on this thread. Ends at Idle with `success`,
    // or at `afterFailure` with the reason.
    using Stage = std::function<std::unique_ptr<visualis::StagedBibles>(const QString &path, const std::atomic_bool &stop)>;
    void change(Status status, const QString &abbrev, const QString &success, Status afterFailure, const Stage &stage);
    void setState(Status status, const QString &report = {}, bool failed = false);
    visualis::BundledTranslation translation(const QString &abbrev, const QString &name, const QString &licenseBasis,
                                             const QString &attribution) const;

    QPointer<SongLibrary> m_songs;
    QPointer<BibleLibrary> m_bibles;
    std::unique_ptr<LibraryWorker> m_worker;
    std::function<void()> m_next;   // launches the job that waits for a stopped one to end
    Status m_status = Status::Idle;
    QString m_fileName;
    std::shared_ptr<const visualis::BibleFile> m_file;
    QString m_report;
    bool m_failed = false;
    LibraryWorker::Job m_before;
};
