#pragma once

#include "scripture/biblelibrary.h"
#include "scripture/reference.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <optional>

class ApiBibles;

// A passage the operator types, with the translation picked for it (#637). Search has one (GlobalSearch::passage),
// and so does AddReadingDialog. The pick is for this lookup only and never changes the church's default.
//
// The operator picks a translation with a click, with Cmd+T, or by typing its abbreviation after the reference.
// Cmd+T counts as a click. The class stores the click and the typed abbreviation separately, and uses the later one.
// Deleting the abbreviation restores the click, or the default if there was no click. Correcting the reference keeps
// the click. An empty text clears it. Once the passage was added or shown (setUsed), closing the search clears it too.
// If the search closes without that, as after a refusal, the click stays for another try at the same passage. In both
// cases the click belongs to that passage, so typing another reference clears it.
//
// A passage that must come from API.Bible (#208) is requested after a pause in the typing, or at once after a click.
class PassageQuery : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("scripture/apibibles.h")
    Q_PROPERTY(BibleLibrary *bibles READ bibles WRITE setBibles NOTIFY changed)
    // Sets the object that fetches API.Bible text. Without it, a passage whose text is missing only shows a problem.
    Q_PROPERTY(ApiBibles *fetcher READ fetcher WRITE setFetcher NOTIFY changed)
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
    // Why `translation` can't show the passage now. Empty when it can, and while its text is being fetched.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // Whether the text is being fetched from API.Bible, and the message that says so.
    Q_PROPERTY(bool getting READ getting NOTIFY changed)
    Q_PROPERTY(QString progress READ progress NOTIFY changed)
    // The translation to offer when API.Bible is slow or can't send the text. This is the church's default or its
    // fallback, whichever can show the passage now. Empty when neither can.
    Q_PROPERTY(QString instead READ instead NOTIFY changed)

public:
    explicit PassageQuery(QObject *parent = nullptr);

    BibleLibrary *bibles() const { return m_bibles; }
    void setBibles(BibleLibrary *bibles);
    ApiBibles *fetcher() const;
    void setFetcher(ApiBibles *fetcher);
    QString text() const { return m_text; }
    void setText(const QString &text);
    bool ok() const { return m_read.ok(); }
    QString reference() const { return m_read.display; }
    QString query() const { return m_read.written; }
    QString error() const { return m_read.error; }
    QString translation() const;
    QVariantList translations() const;
    QString problem() const { return m_problem; }
    bool getting() const { return m_getting; }
    QString progress() const;
    QString instead() const { return m_instead; }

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

    static constexpr int kPauseMs = 500;    // in the typing, before asking for the text
    static constexpr int kSlowMs = 3000;    // after which `instead` is offered
    // For tests.
    void setWaits(int pauseMs, int slowMs)
    {
        m_ask.setInterval(pauseMs);
        m_slow.setInterval(slowMs);
    }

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
    void choose(const QString &abbrev);
    void ask();
    // The state of the text that must come from API.Bible, and when to request it.
    void followText();
    QString findInstead() const;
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

    QPointer<ApiBibles> m_fetcher;
    QString m_followed;   // the translation and passage that followText() last saw
    QList<visualis::VerseRange> m_followedRanges;
    bool m_getting = false;
    bool m_isSlow = false;
    QString m_instead;
    QTimer m_ask;
    QTimer m_slow;
};
