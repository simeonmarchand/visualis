#pragma once

#include "library/libraryworker.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class QJSEngine;
class QQmlEngine;
class ServiceList;
class SongLibrary;

namespace visualis {
struct PrintSheet;
}

// Prints a service or a song, from the item's own Print… or from File > Print… (#432). It makes a PDF and
// opens it in the computer's PDF app, which is Preview on a Mac. The operator prints or saves it there.
// Visualis is a QGuiApplication, so it can't show Qt's own print dialog. A LibraryWorker writes each PDF
// to a new file in the cache folder, because Preview may still have the last one open.
class SheetPrinter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    // What the operator should know about the last print, either why it failed or what its PDF is missing.
    // It is empty while a print runs, and when there is nothing to report.
    Q_PROPERTY(QString report READ report NOTIFY changed)

public:
    enum class Kind { Service, Song };
    Q_ENUM(Kind)
    // Done means the PDF is open in the PDF app. Idle is the state before the first print and after a
    // cancelled one.
    enum class Status { Idle, Running, Done, Failed };
    Q_ENUM(Status)

    // Opens the PDF at `path`, and returns whether an app opened it.
    using Opener = std::function<bool(const QString &path)>;

    SheetPrinter(SongLibrary *songs, ServiceList *services, QObject *parent = nullptr);
    ~SheetPrinter() override;
    static SheetPrinter *create(QQmlEngine *qml, QJSEngine *);

    // Makes the PDF of service or library song `id`, and opens it. The service doesn't have to be open. A
    // song prints in its default arrangement. `withWords` applies to a service. A song always prints its
    // words. Returns false when nothing starts, because a print is already running or because this one
    // failed. If it failed, `report` says why.
    Q_INVOKABLE bool print(Kind kind, const QString &id, bool withWords);
    // Stops a running print, so its PDF doesn't open, and clears the last print's report.
    Q_INVOKABLE void reset();

    Status status() const { return m_status; }
    bool running() const { return m_status == Status::Running; }
    QString report() const { return m_report; }

    // The folder for the PDFs. The next print deletes any PDF over a day old. Tests set their own folder.
    QString folder() const { return m_folder; }
    void setFolder(const QString &folder) { m_folder = folder; }
    // Tests replace this, so that no test opens Preview.
    void setOpener(Opener opener) { m_open = std::move(opener); }
    // Tests set this. It runs on the worker thread before the PDF is written.
    void setBeforePrint(LibraryWorker::Job before) { m_beforePrint = std::move(before); }

signals:
    void changed();

private:
    // Gets what to print from the library. If it has no value, `problem` says why.
    std::optional<visualis::PrintSheet> sheetFor(Kind kind, const QUuid &id, bool withWords, QString *problem) const;
    void start(const visualis::PrintSheet &sheet);
    void finish(const QString &path, const QString &error);
    void set(Status status, const QString &report = {});

    SongLibrary *m_songs;
    ServiceList *m_services;
    std::unique_ptr<LibraryWorker> m_worker;
    QString m_folder;
    Status m_status = Status::Idle;
    QString m_report;
    QStringList m_notInPdf;   // what the running print's PDF doesn't have, for the report
    Opener m_open;
    LibraryWorker::Job m_beforePrint;
};
