#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <functional>
#include <utility>

// A fake API.Bible server on localhost (#208). It answers each path with what on() set, ignoring the query, and
// answers any other path with 404. It records the requests it receives.
class FakeApiBible : public QObject
{
public:
    struct Reply {
        int status = 200;
        QByteArray body;
        QByteArray location;   // for a redirect
        bool held = false;     // waits for release()
        bool cutOff = false;   // promises more than it sends, then closes
    };
    struct Request {
        QByteArray path;
        QByteArray query;
        QByteArray head;   // the request line and headers
    };
    QList<Request> requests;

    FakeApiBible()
    {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = m_server.nextPendingConnection())
                connect(s, &QTcpSocket::readyRead, s, [this, s] { read(s); });
        });
    }

    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/v1").arg(m_server.serverPort())); }
    void on(const QByteArray &path, const Reply &reply) { m_replies[path] = reply; }
    // Sends the held answers to the requests that have arrived.
    void release()
    {
        for (const auto &send : std::exchange(m_held, {}))
            send();
    }
    QList<QByteArray> paths() const
    {
        QList<QByteArray> out;
        for (const Request &r : requests)
            out << r.path;
        return out;
    }

    // An answer for a chapter with these verses, numbered 1 to n.
    static QByteArray chapter(const QString &book, int chapter, const QStringList &verses)
    {
        QJsonArray items;
        for (qsizetype i = 0; i < verses.size(); ++i) {
            const QString n = QString::number(i + 1);
            items << QJsonObject{{"type", "tag"}, {"name", "verse"},
                                 {"attrs", QJsonObject{{"number", n}, {"style", "v"}}},
                                 {"items", QJsonArray{QJsonObject{{"type", "text"}, {"text", n}}}}};
            items << QJsonObject{{"type", "text"}, {"text", verses[i]},
                                 {"attrs", QJsonObject{{"verseId", QStringLiteral("%1.%2.%3").arg(book).arg(chapter).arg(n)}}}};
        }
        const QJsonObject block{{"type", "tag"}, {"name", "para"}, {"attrs", QJsonObject{{"style", "p"}}}, {"items", items}};
        const QJsonObject data{{"id", QStringLiteral("%1.%2").arg(book).arg(chapter)}, {"content", QJsonArray{block}},
                               {"verseCount", verses.size()}, {"copyright", "PUBLIC DOMAIN"}};
        return QJsonDocument(QJsonObject{{"data", data}}).toJson(QJsonDocument::Compact);
    }

private:
    void read(QTcpSocket *s)
    {
        const QByteArray head = s->property("head").toByteArray() + s->readAll();
        s->setProperty("head", head);
        if (!head.contains("\r\n\r\n"))
            return;
        const QByteArray target = head.split(' ').value(1);
        const qsizetype mark = target.indexOf('?');
        const QByteArray path = mark < 0 ? target : target.left(mark);
        requests << Request{path, mark < 0 ? QByteArray() : target.mid(mark + 1), head};

        const Reply reply = m_replies.value(path, {404, "{}"});
        QByteArray out = "HTTP/1.1 " + QByteArray::number(reply.status) + " X\r\nContent-Type: application/json\r\n";
        if (!reply.location.isEmpty())
            out += "Location: " + reply.location + "\r\n";
        out += "Content-Length: " + QByteArray::number(reply.body.size() + (reply.cutOff ? 1000 : 0))
            + "\r\nConnection: close\r\n\r\n" + reply.body;
        const auto send = [s = QPointer<QTcpSocket>(s), out] {
            if (!s)
                return;
            s->write(out);
            s->disconnectFromHost();
        };
        if (reply.held)
            m_held << send;
        else
            send();
    }

    QTcpServer m_server;
    QHash<QByteArray, Reply> m_replies;
    QList<std::function<void()>> m_held;
};
