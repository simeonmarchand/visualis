#pragma once

#include "scripture/biblelibrary.h"
#include "scripture/reference.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <optional>

// A passage the operator types, with the translation picked for it (#637). Search has one (GlobalSearch::passage),
// and so does AddReadingDialog. The pick is for this lookup only and never changes the church's default.
//
// The operator clicks a translation (or steps to it with the key), or types its abbreviation after the reference.
// The two are kept apart, and the later one counts. Deleting the abbreviation goes back to the click, or else to
// the default. A click stays while the reference is corrected. It ends with an empty text, and after the passage
// was added or shown (used), with another reference or when the search closes.
class PassageQuery : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(BibleLibrary *bibles READ bibles WRITE setBibles NOTIFY changed)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
    // The text as readReference has it: whether it reads, its display form ("John 3:16"), what to add or show it
    // with (as typed, without the translation), and why it can't be read.
    Q_PROPERTY(bool ok READ ok NOTIFY changed)
    Q_PROPERTY(QString reference READ reference NOTIFY changed)
    Q_PROPERTY(QString query READ query NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // The picked translation's abbreviation, or else the church's default.
    Q_PROPERTY(QString translation READ translation NOTIFY changed)
    // {abbrev, name}: the translations to pick from, the church's default first. The others are the registry's that
    // are ready, as Edit's picker lists them.
    Q_PROPERTY(QVariantList translations READ translations NOTIFY translationsChanged)
    // Why `translation` can't show the passage now (BibleLibrary::whyNotShown). Empty when it can.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    explicit PassageQuery(QObject *parent = nullptr);

    BibleLibrary *bibles() const { return m_bibles; }
    void setBibles(BibleLibrary *bibles);
    QString text() const { return m_text; }
    void setText(const QString &text);
    bool ok() const { return m_read.ok(); }
    QString reference() const { return m_read.display; }
    QString query() const { return m_read.written; }
    QString error() const { return m_read.error; }
    QString translation() const;
    QVariantList translations() const;
    QString problem() const { return m_problem; }

    // Does nothing for one that isn't in `translations`.
    Q_INVOKABLE void pick(const QString &abbrev);
    // Picks the one after the picked one, and the first after the last.
    Q_INVOKABLE void pickNext();
    // The passage was added or shown.
    Q_INVOKABLE void used();
    // The search closed.
    Q_INVOKABLE void closed();

signals:
    void changed();
    void translationsChanged();

private:
    struct Choice {
        QString abbrev;
        QString name;
        bool operator==(const Choice &) const = default;
    };

    void biblesChanged();
    void read();     // the text, again
    void update();   // after the text, the pick or the Bibles changed
    void endClick();
    bool offers(const QString &abbrev) const;

    QPointer<BibleLibrary> m_bibles;
    QString m_text;
    visualis::ReadReference m_read;
    QList<Choice> m_choices;
    QString m_default;            // as m_choices has it
    QString m_clicked;            // empty: none
    QString m_typed;              // the abbreviation in the text when it last read; empty: none
    bool m_clickIsLater = false;  // than m_typed
    std::optional<QList<visualis::VerseRange>> m_used;   // the verses added or shown, until the click ends
    QString m_problem;
};
