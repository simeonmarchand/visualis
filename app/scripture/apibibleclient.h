#pragma once

#include "scripture/apibible.h"

#include <QByteArray>
#include <QObject>
#include <QQueue>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

// Why API.Bible gave no answer that can be used.
struct ApiBibleError {
    enum Kind {
        None,
        BadKey,       // nothing will work until the church changes its key
        NotAllowed,   // the key works, but not for this Bible
        NotFound,     // no such Bible or chapter
        Busy,         // too many requests, or the month's are used up
        Offline,
        Server,
        Malformed,    // it answered, but not with something that can be read
    };
    Kind kind = None;
    int httpStatus = 0;
    QString message;   // for the operator; never has the key, the address or Bible text in it

    explicit operator bool() const { return kind != None; }
};

// Asks API.Bible for the Bibles a key can use and for their chapters (#208, https://docs.api.bible).
//
// Every call returns at once and answers later through its callback. Requests go out one at a time, in the order
// asked. Destroying the client ends the request in flight, and no callback runs after that.
class ApiBibleClient : public QObject
{
    Q_OBJECT

public:
    template <typename T>
    using Done = std::function<void(const T &, const ApiBibleError &)>;

    static QUrl defaultBaseUrl() { return QUrl(QStringLiteral("https://rest.api.bible/v1")); }

    // The key goes only into a request header. It isn't logged.
    ApiBibleClient(QNetworkAccessManager *network, const QUrl &baseUrl, const QByteArray &key, QObject *parent = nullptr);

    // The English Bibles that the key can use, with their copyright notices.
    void bibles(Done<visualis::ApiBibleList> done);
    void chapter(const QString &bibleId, const QString &book, int chapter, Done<visualis::ApiBibleChapter> done);

    // For tests: a shorter time to wait for an answer that never comes.
    void setTransferTimeoutMs(int ms) { m_timeoutMs = ms; }

private:
    using Answered = std::function<void(const QByteArray &body, const ApiBibleError &)>;
    struct Request {
        QUrl url;
        ApiBibleError::Kind forbidden;   // what a 403 means for this request
        Answered answered;
    };

    QUrl endpoint(const QStringList &segments, const QList<std::pair<QString, QString>> &query) const;
    void send(Request request);
    void sendNext();
    void finished(QNetworkReply *reply, const Request &request);

    QNetworkAccessManager *m_network;
    const QUrl m_baseUrl;
    const QByteArray m_key;
    int m_timeoutMs = 15000;
    QQueue<Request> m_waiting;
    QNetworkReply *m_reply = nullptr;   // the request in flight
};
