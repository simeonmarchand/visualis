#pragma once

#include "scripture/passagepaste.h"

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// PastePassageDialog's preview (Phase 4 spec, section 7): parses the pasted text against the
// reading's reference each time either changes.
class PassagePastePreview : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString reference READ reference WRITE setReference NOTIFY changed)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
    // {label, text, missing, paragraph} per verse, for the preview. `label` is the verse
    // number, or chapter:verse when the passage covers more than one chapter.
    Q_PROPERTY(QVariantList verses READ verses NOTIFY changed)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    // A reference that can't be read is one of these, even before anything is pasted. Blank
    // text adds none: there's nothing to match yet, and `ok` is false.
    Q_PROPERTY(QStringList mismatches READ mismatches NOTIFY changed)
    Q_PROPERTY(bool ok READ ok NOTIFY changed)
    // The parsed passage: {reference, text, verses: [{book, chapter, verse, text, markup,
    // paragraph, missing}]}, with `reference` as the display form and `text` as pasted.
    Q_PROPERTY(QVariantMap passage READ passage NOTIFY changed)

public:
    explicit PassagePastePreview(QObject *parent = nullptr);

    QString reference() const { return m_reference; }
    void setReference(const QString &reference);
    QString text() const { return m_text; }
    void setText(const QString &text);

    QVariantList verses() const;
    QStringList warnings() const { return m_parsed.warnings; }
    QStringList mismatches() const { return m_parsed.mismatches; }
    bool ok() const { return m_parsed.ok(); }
    QVariantMap passage() const;

signals:
    void changed();

private:
    void parse();

    QString m_reference;
    QString m_text;
    visualis::PastedPassage m_parsed;
};
