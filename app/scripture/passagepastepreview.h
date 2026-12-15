#pragma once

#include "scripture/passagepaste.h"

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// PastePassageDialog's preview (Phase 4 spec, section 7): parses the pasted text against the
// reading's reference each time either changes. While the reading's stored text is unchanged,
// the preview parses it against the reference it was pasted for instead, as the slides do (#444).
class PassagePastePreview : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString reference READ reference WRITE setReference NOTIFY referenceChanged)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    // The text the reading keeps, and the reference it was pasted for (itempassage::pastedFor,
    // empty for text from before #210). While `text` is that stored text and that reference
    // names the same verses as `reference`, the preview parses the text against it. The repeated
    // verses of an overlapping reference then still match after the reference merges. Empty for
    // a new paste.
    Q_PROPERTY(QString storedText READ storedText WRITE setStoredText NOTIFY storedTextChanged)
    Q_PROPERTY(QString storedFor READ storedFor WRITE setStoredFor NOTIFY storedForChanged)
    // The bibles.sqlite whose versification says where a whole chapter ends; the bundled one
    // unless set. Without it, a whole chapter's end isn't checked, with a warning.
    Q_PROPERTY(QString biblesPath READ biblesPath WRITE setBiblesPath NOTIFY biblesPathChanged)
    // {label, text, missing, paragraph, dropped} per verse, for the preview. `label` is the
    // verse number, or chapter:verse when the passage covers more than one chapter; `dropped`
    // lists the lines dropped after the verse's start, such as a heading or "Selah".
    Q_PROPERTY(QVariantList verses READ verses NOTIFY resultChanged)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY resultChanged)
    // A reference that can't be read is one of these, even before anything is pasted. Blank
    // text adds none: there's nothing to match yet, and `ok` is false.
    Q_PROPERTY(QStringList mismatches READ mismatches NOTIFY resultChanged)
    Q_PROPERTY(bool ok READ ok NOTIFY resultChanged)

public:
    explicit PassagePastePreview(QObject *parent = nullptr);

    QString reference() const { return m_reference; }
    void setReference(const QString &reference);
    QString text() const { return m_text; }
    void setText(const QString &text);
    QString storedText() const { return m_storedText; }
    void setStoredText(const QString &text);
    QString storedFor() const { return m_storedFor; }
    void setStoredFor(const QString &reference);
    QString biblesPath() const { return m_biblesPath; }
    void setBiblesPath(const QString &path);

    QVariantList verses() const;
    QStringList warnings() const { return m_parsed.warnings; }
    QStringList mismatches() const { return m_parsed.mismatches; }
    bool ok() const { return m_parsed.ok(); }

signals:
    void referenceChanged();
    void textChanged();
    void storedTextChanged();
    void storedForChanged();
    void biblesPathChanged();
    // Only when the parse comes out different, so typing doesn't rebuild the preview's rows.
    void resultChanged();

private:
    QString parsedAgainst() const;
    void reparse();
    void countChapters(const QString &against);
    void parse();

    QString m_reference;
    QString m_text;
    QString m_storedText;
    QString m_storedFor;
    QString m_biblesPath;
    QString m_against;   // the reference countChapters last read
    QList<visualis::VerseRange> m_ranges;
    QString m_referenceError;
    visualis::ChapterLengths m_lengths;   // every chapter the reference touches
    visualis::PastedPassage m_parsed;
};
