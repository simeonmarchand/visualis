#include "text/htmltext.h"

#include <QElapsedTimer>
#include <QtTest>

using namespace visualis;

class HtmlTextTest : public QObject
{
    Q_OBJECT

private slots:
    void givesTheWords_data()
    {
        QTest::addColumn<QString>("html");
        QTest::addColumn<QString>("text");
        QTest::newRow("empty") << "" << "";
        QTest::newRow("plain") << "Just  words\n here" << "Just words here";
        QTest::newRow("paragraphs") << "<h1>A</h1><p>B<br/>C</p><div>D</div>" << "A\nB\nC\nD";
        QTest::newRow("inline tags") << "<p>A <b>bo</b>ld <a href='x'>link</a>.</p>" << "A bold link.";
        QTest::newRow("dropped") << "<head><title>T</title></head><STYLE>p{}</STYLE><script>x<y</script><ul><li>L</li></ul>A" << "A";
        QTest::newRow("dropped and never closed") << "A<ul><li>L" << "A";
        QTest::newRow("a tag that never ends") << "A <b" << "A";
        QTest::newRow("named entities") << "&lt;A&gt; &amp;&nbsp;&quot;B&quot; &copy;" << QStringLiteral("<A> & \"B\" ©");
        QTest::newRow("numbers") << "&#233;&#xE9;&#X1F54A;" << QString::fromUtf8("éé🕊");
        QTest::newRow("not entities") << "A & B; &unknown; &#0; &#xD800; &#99999999999; &;" << "A & B; &unknown; &#0; &#xD800; &#99999999999; &;";
        QTest::newRow("a byte order mark") << QString(QChar(0xfeff)) + "A" << "A";
    }

    void givesTheWords()
    {
        QFETCH(QString, html);
        QFETCH(QString, text);
        QCOMPARE(plainTextOfHtml(html), text);
    }

    // Pages that would take minutes if anything were searched to the end again and again.
    void aCraftedPageIsQuick_data()
    {
        QTest::addColumn<QString>("html");
        constexpr int kLength = 4'000'000;
        QTest::newRow("&") << QString(kLength, '&');
        QTest::newRow("<") << QString(kLength, '<');
        QTest::newRow("<ul>") << QStringLiteral("<ul>").repeated(kLength / 4);
        QTest::newRow("<ul></ul>") << QStringLiteral("<ul></ul>").repeated(kLength / 9);
    }

    void aCraftedPageIsQuick()
    {
        QFETCH(QString, html);
        // Stops a slow reader, so that a failure doesn't take minutes.
        std::atomic_bool stop = false;
        std::unique_ptr<QThread> watchdog(QThread::create([&stop] {
            for (int i = 0; i < 100 && !stop; ++i)
                QThread::msleep(100);
            stop = true;
        }));
        watchdog->start();
        QElapsedTimer timer;
        timer.start();
        plainTextOfHtml(html, &stop);
        const bool inTime = !stop;
        stop = true;
        watchdog->wait();
        QVERIFY2(inTime, qPrintable(QStringLiteral("%1 ms").arg(timer.elapsed())));
    }

    void stopsWhenAsked()
    {
        const std::atomic_bool stop = true;
        QCOMPARE(plainTextOfHtml("<p>A</p>", &stop), "");
    }
};

QTEST_GUILESS_MAIN(HtmlTextTest)
#include "tst_htmltext.moc"
