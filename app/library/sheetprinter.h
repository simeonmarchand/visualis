#pragma once

#include "library/libraryworker.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

class QJSEngine;
class QQmlEngine;
class ServiceList;
class SongLibrary;

namespace visualis {
struct PrintSheet;
}

// Prints a service or a song, from its Print… or File > Print… (#432). It makes a PDF and opens it in the
// computer's PDF app, Preview on a Mac, where the operator prints or saves it. The app is a
// QGuiApplication, so it can't show Qt's own print dialog. The PDF is written on a LibraryWorker, to a new
// file in the cache folder each time, because Preview may still have the last one open.
class SheetPrinter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool running READ running NOTIFY changed)
    // Why the last print failed. Empty when it didn't.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // Names the songs whose newest typing isn't in the PDF, because it isn't saved yet. Empty when none is.
    Q_PROPERTY(QString note READ note NOTIFY changed)

public:
    // Opens the PDF at `path`, and returns whether an app took it.
    using Opener = std::function<bool(const QString &path)>;

    SheetPrinter(SongLibrary *songs, ServiceList *services, QObject *parent = nullptr);
    ~SheetPrinter() override;
    static SheetPrinter *create(QQmlEngine *qml, QJSEngine *);

    // Makes and opens a service's PDF, with or without its words. The service doesn't have to be the open
    // one. Returns false when nothing starts: one is running, or `problem` says why.
    Q_INVOKABLE bool printService(const QString &id, bool withWords);
    // A library song's, in its default arrangement.
    Q_INVOKABLE bool printSong(const QString &id);
    // Stops a running print, so its PDF doesn't open, and forgets the last one's problem and note.
    Q_INVOKABLE void reset();

    bool running() const { return m_worker != nullptr; }
    QString problem() const { return m_problem; }
    QString note() const { return m_note; }

    // Where the PDFs go. Those over a day old are deleted at the next print. Tests set their own folder.
    QString folder() const { return m_folder; }
    void setFolder(const QString &folder) { m_folder = folder; }
    // Tests replace this, so that no test opens Preview.
    void setOpener(Opener opener) { m_open = std::move(opener); }
    // Tests set this. It runs on the worker thread before the PDF is written.
    void setBeforePrint(LibraryWorker::Job before) { m_beforePrint = std::move(before); }

signals:
    void changed();
    // The PDF at `path` is open in the PDF app.
    void opened(const QString &path);

private:
    bool fail(const QString &problem);   // returns false
    // Starts the worker. `unsaved` names the printed songs with typing that isn't saved yet.
    void start(const visualis::PrintSheet &sheet, const QStringList &unsaved);
    void finish(const QString &path, const QString &error);

    SongLibrary *m_songs;
    ServiceList *m_services;
    std::unique_ptr<LibraryWorker> m_worker;
    QString m_folder;
    QString m_problem;
    QString m_note;
    Opener m_open;
    LibraryWorker::Job m_beforePrint;
};
