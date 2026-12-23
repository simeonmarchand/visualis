#pragma once

#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Whether the document open in an editor is live, and which of its slides is the live one (#578).
// Edit and Reflow each have one. LiveMark says whether the audience sees that slide.
class LiveDocument : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    // The open document, as SlideSession::documentId: a song's id or a service item's id.
    Q_PROPERTY(QString documentId READ documentId WRITE setDocumentId NOTIFY documentIdChanged)
    // The slides the editor lists, in its order, as {key, text}. A repeated group's slides repeat.
    Q_PROPERTY(QVariantList slides READ slides WRITE setSlides NOTIFY slidesChanged)
    Q_PROPERTY(bool live READ live NOTIFY changed)
    // The live slide's place in `slides`, or -1. When a group repeats, the second time it plays is the
    // second time it's listed. If the editor lists it fewer times than the service plays it, this is the
    // last one listed. It's also -1 while the slide's text isn't the text that went live. A song live from
    // the library stays as it went live (#44), so after an edit its key can name another slide.
    Q_PROPERTY(int row READ row NOTIFY changed)

public:
    explicit LiveDocument(QObject *parent = nullptr);
    // Without the QML engine (tests).
    explicit LiveDocument(visualis::LiveState *live, QObject *parent = nullptr);

    void classBegin() override {}
    void componentComplete() override;

    QString documentId() const { return m_documentId; }
    void setDocumentId(const QString &id);
    QVariantList slides() const { return m_slides; }
    void setSlides(const QVariantList &slides);
    bool live() const { return m_isLive; }
    int row() const { return m_row; }

signals:
    void documentIdChanged();
    void slidesChanged();
    void changed();

private:
    void follow(visualis::LiveState *live);
    void update();

    QPointer<visualis::LiveState> m_live;
    QString m_documentId;
    QVariantList m_slides;
    bool m_isLive = false;
    int m_row = -1;
};
