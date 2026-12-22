#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

class DeleteKey;

// Marks a list row as something the Delete key can remove (#557). It draws nothing. Fill the row
// with it, and run the row's own Delete command in onRequested. Disable it while that command is
// disabled for the row. A slide's row also runs the Edit menu's commands, in onCommandRequested (#558).
class DeleteTarget : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    // "<kind>:<id>", such as "item:<uuid>". A row rebuilt for the same thing has the same key. The key
    // is empty when the row has nothing to delete.
    Q_PROPERTY(QString key READ key WRITE setKey NOTIFY keyChanged)
    // Whether Delete would act on this row's thing, so the row can show it as selected.
    Q_PROPERTY(bool picked READ picked NOTIFY pickedChanged)

public:
    using QQuickItem::QQuickItem;

    QString key() const { return m_key; }
    void setKey(const QString &key);
    bool picked() const { return m_picked; }

signals:
    void keyChanged();
    void pickedChanged();
    void requested();   // Delete was pressed for this row
    void commandRequested(const QString &command);   // as given to DeleteKey::run

protected:
    void componentComplete() override;

private:
    void updatePicked();

    QString m_key;
    QPointer<DeleteKey> m_deleteKey;   // the engine's; null outside QML
    bool m_picked = false;
};

// What the Delete key acts on (#557), which is the last thing clicked if that is a DeleteTarget. The
// lists don't take focus (#24), so focus can't be used to find it. A list calls pick() when a click
// selects a row. Any other mouse press in that window clears the pick. Main and SettingsWindow each
// have a DeleteShortcut that calls press(). The Edit menu's slide commands act on the same pick, through
// run() (#558).
class DeleteKey : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The picked row's key, or "" for none.
    Q_PROPERTY(QString picked READ picked NOTIFY pickedChanged)
    // The window the picked row is in, or null.
    Q_PROPERTY(QQuickWindow *window READ window NOTIFY pickedChanged)

public:
    using QObject::QObject;

    QString picked() const { return m_picked; }
    QQuickWindow *window() const { return m_window; }

    Q_INVOKABLE void pick(DeleteTarget *target);
    // Picks the row with this key in `in`'s window, for a list that's only now being shown.
    Q_INVOKABLE void pickKey(const QString &key, QQuickItem *in);
    // Clears the pick if it's of this kind, for a list whose keys can later refer to other rows.
    Q_INVOKABLE void forget(const QString &kind);
    // Asks the picked row to delete itself if it's enabled and on screen. This clears the pick, so one
    // click allows one deletion.
    Q_INVOKABLE void press();
    // Asks the picked row, under the same conditions, to run another command, such as "copy". The pick
    // stays, so Paste can follow Copy without another click.
    Q_INVOKABLE void run(const QString &command);

signals:
    void pickedChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void set(const QString &key, QQuickWindow *window);
    DeleteTarget *pickedTarget() const;   // null unless the picked row is enabled and on screen

    QString m_picked;
    QPointer<QQuickWindow> m_window;
};
