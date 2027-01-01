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
// The operator picks a translation with a click, with Cmd+T, or by typing its abbreviation after the reference.
// Cmd+T counts as a click. The class stores the click and the typed abbreviation separately, and uses the later one.
// Deleting the abbreviation restores the click, or the default if there was no click. Correcting the reference keeps
// the click. An empty text clears it. Once the passage was added or shown (setUsed), closing the search clears it too.
// If the search closes without that, as after a refusal, the click stays for another try at the same passage. In both
// cases the click belongs to that passage, so typing another reference clears it.
class PassageQuery : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(BibleLibrary *bibles READ bibles WRITE setBibles NOTIFY changed)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
    // The result of readReference for the text. It has whether the text can be read, its display form ("John 3:16"),
    // the text to add or show it with (as typed, without the translation), and why it can't be read.
    Q_PROPERTY(bool ok READ ok NOTIFY changed)
    Q_PROPERTY(QString reference READ reference NOTIFY changed)
    Q_PROPERTY(QString query READ query NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // The picked translation's abbreviation, or the church's default when none is picked.
    Q_PROPERTY(QString translation READ translation NOTIFY changed)
    // The translations to pick from, as {abbrev, name}, with the church's default first. The others are the ones in
    // the registry that are ready, as in Edit's picker.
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

    // Does nothing for a translation that isn't in `translations`.
    Q_INVOKABLE void pick(const QString &abbrev);
    // Picks the translation after the picked one. After the last, it picks the first.
    Q_INVOKABLE void pickNext();
    // Whether the passage was added or shown just now. When that was refused, or is about to be tried, this is false,
    // and closing the search keeps the pick for the same passage.
    Q_INVOKABLE void setUsed(bool used);
    // Ends the click, for a dialog that opens.
    Q_INVOKABLE void startOver();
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
    std::optional<QList<visualis::VerseRange>> m_clickIsFor;   // other verses end the click; unset: none do yet
    bool m_used = false;          // the last Add or Show live went through, so closing ends the click
    QString m_problem;
};
