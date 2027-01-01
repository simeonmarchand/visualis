#pragma once

#include "scripture/apibible.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

// Why API.Bible gave no usable answer.
struct ApiBibleError {
    enum Kind {
        None,
        BadKey,       // nothing will work until the church changes its key
        NotAllowed,   // the key works, but not for this Bible
        NotFound,     // no such Bible or chapter
        Busy,         // too many requests, or the key's requests for the month are used up
        Offline,
        Server,
        Unusable,     // it refused the request, or its answer can't be read, so asking again wouldn't help
    };
    Kind kind = None;
    int httpStatus = 0;
    QString message;   // for the operator; never has the key, the address or Bible text in it

    explicit operator bool() const { return kind != None; }
};

// Asks API.Bible for the Bibles that a key can use and for their chapters (#208, https://docs.api.bible).
//
// Every call returns at once and delivers its answer later through its callback. Destroying the client cancels its
// requests, and no callback runs after that.
class ApiBibleClient : public QObject
{
    Q_OBJECT

public:
    template <typename T>
    using Done = std::function<void(const T &, const ApiBibleError &)>;

    static QUrl defaultBaseUrl() { return QUrl(QStringLiteral("https://rest.api.bible/v1")); }

    // The key is sent only in a request header. It is never logged.
    ApiBibleClient(QNetworkAccessManager *network, const QUrl &baseUrl, const QByteArray &key, QObject *parent = nullptr);

    // Requests the English Bibles that the key can use, with their copyright notices.
    void bibles(Done<visualis::ApiBibleList> done);
    void chapter(const QString &bibleId, const QString &book, int chapter, Done<visualis::ApiBibleChapter> done);

    // For tests. Sets a shorter timeout for requests.
    void setTransferTimeoutMs(int ms) { m_timeoutMs = ms; }

private:
    using Answered = std::function<void(const QByteArray &body, const ApiBibleError &)>;
    struct Request {
        QUrl url;
        ApiBibleError::Kind forbidden;   // what a 403 means for this request
        Answered answered;
    };

    QUrl endpoint(const QStringList &segments, const QList<std::pair<QString, QString>> &query) const;
    void send(const Request &request);
    void finished(QNetworkReply *reply, const Request &request);

    QNetworkAccessManager *m_network;
    const QUrl m_baseUrl;
    const QByteArray m_key;
    int m_timeoutMs = 15000;
};
