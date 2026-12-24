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
    // The open document's id, as in SlideSession::documentId. It is a song's id or a service item's id.
    Q_PROPERTY(QString documentId READ documentId WRITE setDocumentId NOTIFY documentIdChanged)
    // The slides the editor lists, in its order, as {key, text}. A repeated group's slides are listed each time.
    Q_PROPERTY(QVariantList slides READ slides WRITE setSlides NOTIFY slidesChanged)
    Q_PROPERTY(bool live READ live NOTIFY changed)
    // The live slide's index in `slides`, or -1. When a group repeats, its second play matches its second
    // listing. If the editor lists the group fewer times than the service plays it, this is the last listing.
    // This is also -1 while the slide's text differs from the text that went live. A song live from the
    // library stays as it went live (#44), so after an edit its key can name a different slide.
    Q_PROPERTY(int row READ row NOTIFY changed)

public:
    explicit LiveDocument(QObject *parent = nullptr);
    // For tests, which run without the QML engine.
    explicit LiveDocument(visualis::LiveState *live, QObject *parent = nullptr);

    void classBegin() override {}
    void componentComplete() override;

    QString documentId() const { return m_documentId; }
    void setDocumentId(const QString &id);
    QVariantList slides() const { return m_slides; }
    void setSlides(const QVariantList &slides);
    bool live() const { return m_isLive; }
    int row() const { return m_row; }

    // Whether saving a lyrics edit to song `songId` changes what's live (#581). True only while a service item
    // of the running service plays it. LiveTemplates::editsReachLive excludes an item that is held back
    // (LiveState::heldBack). This includes it, because a lyrics edit can make that item show again.
    static bool editsReachLive(const visualis::LiveState &live, const QString &songId);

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
