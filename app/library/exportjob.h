#pragma once

#include "library/itemexport.h"

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

// Lets QML name the kinds, as in `ExportItem.Song`.
namespace ExportItemForeign {
Q_NAMESPACE
QML_FOREIGN_NAMESPACE(visualis::ExportItem)
QML_NAMED_ELEMENT(ExportItem)
}

// An export that runs in the background (#613). ExportDialog and ExportBanner show it. LibraryExporter and
// SlideExporter write the files.
class ExportJob : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ExportJob is an interface: use LibraryExporter or SlideExporter")
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // The dialog's text, such as "Exporting the song" or "Song exported".
    Q_PROPERTY(QString title READ title NOTIFY reportChanged)
    // What the running export is doing, or how the last one ended. Empty before the first export.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The absolute path of the last export's folder. Empty unless that export succeeded.
    Q_PROPERTY(QString folder READ folder NOTIFY reportChanged)
    // Whether the operator has to see the last export's report, because the export failed or left something out.
    Q_PROPERTY(bool needsLook READ needsLook NOTIFY reportChanged)
    // One line for the banner: the title and the part of the report that the operator needs.
    Q_PROPERTY(QString summary READ summary NOTIFY reportChanged)

public:
    // Idle before the first export, then the outcome of the last one. Cancelled means the operator stopped it.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)

    // Starts exporting the item `id` into a new folder inside `folder`. Returns false and starts nothing if an
    // export is running or no library is open. If the item is deleted before the export reads it, the report
    // calls it `title`.
    Q_INVOKABLE virtual bool exportItem(visualis::ExportItem::Kind kind, const QString &id, const QString &title,
                                        const QUrl &folder) = 0;
    // Stops the running export, which then deletes the files it wrote.
    Q_INVOKABLE virtual void cancel() = 0;
    // Opens the last export's folder in Finder.
    Q_INVOKABLE void showFolder() const;

    Status status() const { return m_state.status; }
    bool running() const { return m_state.status == Status::Running; }
    QString title() const { return m_state.title; }
    QString report() const { return m_state.report; }
    QString folder() const { return m_state.folder; }
    // Whether the last export's report names something that was left out.
    bool hasProblems() const { return !m_state.leftOut.isEmpty(); }
    bool needsLook() const { return m_state.status == Status::Failed || hasProblems(); }
    QString summary() const;

signals:
    void statusChanged();
    void reportChanged();

protected:
    struct State {
        Status status = Status::Idle;
        QString title;
        QString report;
        QString folder;
        QString leftOut;   // for the summary, such as "some things weren't exported". Empty if nothing was.
    };

    using QObject::QObject;

    void set(const State &state);
    void setCancelled();
    void setFailed(const QString &report);
    void setReport(const QString &report);

private:
    State m_state;
};
