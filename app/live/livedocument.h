#pragma once

#include "live/livestate.h"

#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QString>
#include <QStringList>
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
    // The keys of the slides the editor lists, in its order. A repeated group's keys repeat.
    Q_PROPERTY(QStringList slideKeys READ slideKeys WRITE setSlideKeys NOTIFY slideKeysChanged)
    Q_PROPERTY(bool live READ live NOTIFY changed)
    // The live slide's key, or "" when the document isn't live or shows no slide.
    Q_PROPERTY(QString slideKey READ slideKey NOTIFY changed)
    // The live slide's place in `slideKeys`, or -1. When a group repeats, the second time it plays is
    // the second time it's listed. If the editor lists it fewer times than the service plays it, this
    // is the last one listed.
    Q_PROPERTY(int row READ row NOTIFY changed)

public:
    explicit LiveDocument(QObject *parent = nullptr);
    // Without the QML engine (tests).
    explicit LiveDocument(visualis::LiveState *live, QObject *parent = nullptr);

    void classBegin() override {}
    void componentComplete() override;

    QString documentId() const { return m_documentId; }
    void setDocumentId(const QString &id);
    QStringList slideKeys() const { return m_slideKeys; }
    void setSlideKeys(const QStringList &keys);
    bool live() const { return m_isLive; }
    QString slideKey() const { return m_slideKey; }
    int row() const { return m_row; }

signals:
    void documentIdChanged();
    void slideKeysChanged();
    void changed();

private:
    void follow(visualis::LiveState *live);
    void update();

    QPointer<visualis::LiveState> m_live;
    QString m_documentId;
    QStringList m_slideKeys;
    bool m_isLive = false;
    QString m_slideKey;
    int m_row = -1;
};
