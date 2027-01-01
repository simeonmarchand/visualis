#include "scripture/apibible.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace visualis;

namespace {

// Parts of an answer, in the format that https://docs.api.bible/resources/content-output-formats/ shows.
QJsonObject text(const QString &words, const QString &verseId = {})
{
    QJsonObject o{{"type", "text"}, {"text", words}};
    if (!verseId.isEmpty())
        o["attrs"] = QJsonObject{{"verseId", verseId}, {"verseOrgIds", QJsonArray{verseId}}};
    return o;
}

QJsonObject tag(const QString &name, const QString &style, const QJsonArray &items)
{
    return {{"type", "tag"}, {"name", name}, {"attrs", QJsonObject{{"style", style}}}, {"items", items}};
}

QJsonObject para(const QString &style, const QJsonArray &items) { return tag("para", style, items); }
QJsonObject chars(const QString &style, const QJsonArray &items) { return tag("char", style, items); }

QJsonObject number(const QString &n, const QString &sid)
{
    return {{"type", "tag"},
            {"name", "verse"},
            {"attrs", QJsonObject{{"number", n}, {"style", "v"}, {"sid", sid}}},
            {"items", QJsonArray{text(n)}}};
}

QByteArray answer(const QString &id, const QJsonArray &content, int verseCount)
{
    const QJsonObject data{{"id", id},
                           {"bibleId", "0123456789abcdef-01"},
                           {"content", content},
                           {"verseCount", verseCount},
                           {"copyright", "PUBLIC DOMAIN"}};
    return QJsonDocument(QJsonObject{{"data", data}, {"meta", QJsonObject{{"fumsToken", "t"}}}}).toJson();
}

} // namespace

// #208: reading API.Bible's answers. The text in here is made up or from the KJV, which is public domain.
class ApiBibleTest : public QObject
{
    Q_OBJECT

    static Verse verse(const QList<Verse> &all, int n)
    {
        for (const Verse &v : all)
            if (v.verse == n)
                return v;
        return {};
    }

private slots:
    void readsAChaptersVerses()
    {
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("JHN.11", {para("p", {number("35", "JHN 11:35"), text("Jesus wept. ", "JHN.11.35"),
                                         number("36", "JHN 11:36"),
                                         text("Then said the Jews, Behold how he loved him!", "JHN.11.36")})},
                   2),
            "JHN", 11);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verseCount, 2);
        const QList<Verse> expected{
            {"JHN", 11, 35, 35, true, "Jesus wept.", "Jesus wept."},
            {"JHN", 11, 36, 36, false, "Then said the Jews, Behold how he loved him!",
             "Then said the Jews, Behold how he loved him!"},
        };
        QCOMPARE(read.verses, expected);
    }

    void keepsTheStylesThatSlidesShow()
    {
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("JHN.1", {para("p", {number("1", "JHN 1:1"), chars("wj", {text("Follow ", "JHN.1.1"),
                                            chars("add", {text("thou", "JHN.1.1")}), text(" me; ", "JHN.1.1")}),
                                        text("said the ", "JHN.1.1"), chars("nd", {text("Lord", "JHN.1.1")}),
                                        text(" & <he>. ", "JHN.1.1"),
                                        chars("zz-new", {text("Amen.", "JHN.1.1")})})}, 1),
            "JHN", 1);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 1);
        QCOMPARE(read.verses[0].text, "Follow thou me; said the Lord & <he>. Amen.");
        QCOMPARE(read.verses[0].markup, "<wj>Follow <i>thou</i> me;</wj> said the <sc>Lord</sc> &amp; &lt;he&gt;. Amen.");
    }

    // The terms forbid changing the punctuation. The USFX cleanup would change a space before a mark or a thin space.
    void changesNoCharacterOfTheText()
    {
        const QString sent = QStringLiteral("Is it so ? \u201cYes,\u202f\u2019 he said\u00a0\u2014 \u201d \u00b6 \"no\" .");
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("JHN.1", {para("p", {number("1", "JHN 1:1"), text(sent, "JHN.1.1")})}, 1), "JHN", 1);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.value(0).text, sent);
        QCOMPARE(read.verses.value(0).markup, sent);
    }

    // The layout is a guess: nobody has seen how API.Bible sends a table, such as the census in Numbers 1.
    void keepsATablesCellsApart()
    {
        const auto tag = [](const QString &name, const QJsonArray &items) {
            return QJsonObject{{"type", "tag"}, {"name", name}, {"attrs", QJsonObject{{"style", name}}}, {"items", items}};
        };
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("NUM.1", {para("p", {number("1", "NUM 1:1"), text("The count:", "NUM.1.1")}),
                             tag("table", {tag("row", {tag("cell", {text("Reuben", "NUM.1.1")}), tag("cell", {text("46,500", "NUM.1.1")})}),
                                           tag("row", {tag("cell", {number("2", "NUM 1:2"), text("Simeon", "NUM.1.2")}),
                                                       tag("cell", {text("59,300", "NUM.1.2")})})})}, 2),
            "NUM", 1);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 2);
        QCOMPARE(read.verses[0].text, "The count: Reuben 46,500");
        QCOMPARE(read.verses[0].markup, "The count:<br>Reuben 46,500");
        QCOMPARE(read.verses[1].text, "Simeon 59,300");
        QCOMPARE(read.verses[1].markup, "Simeon 59,300");
    }

    void aTablesFirstCellKeepsItsWordsTogether()
    {
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("NUM.1", {tag("table", "table", {tag("row", "tr", {tag("cell", "tc1", {number("1", "NUM 1:1"),
                                                                                         chars("nd", {text("Lord", "NUM.1.1")}),
                                                                                         text("’s share", "NUM.1.1")})})})}, 1),
            "NUM", 1);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses[0].text, "Lord’s share");
    }

    // For the log, when an answer can't be read. It must help, and never have words of the text in it.
    void describesAnAnswerWithoutItsText()
    {
        const QString shape = describeApiBibleAnswer(
            answer("JHN.3", {para("p", {number("1", "JHN 3:1"), chars("wj", {text("Secret words", "JHN.3.1")}),
                                        number("2 Secret", "JHN 3:2")})}, 36));
        for (const char *part : {"content copyright id verseCount", "1 block", "para", "verse", "text", "wj", "number", "verseId",
                                 "JHN.3.1"})
            QVERIFY2(shape.contains(QLatin1String(part)), qPrintable(QString::fromLatin1(part) + " / " + shape));
        QVERIFY2(shape.contains("a number that can't be read: 8 characters"), qPrintable(shape));
        QVERIFY2(!shape.contains("Secret"), qPrintable(shape));
        QVERIFY(describeApiBibleAnswer(answer("JHN.3", {para("p", {number("3:1", "")})}, 1)).contains("can't be read: \"3:1\""));

        QVERIFY2(shape.contains("id: \"JHN.3\""), qPrintable(shape));
        QVERIFY2(shape.contains("keys: attrs items name text type"), qPrintable(shape));
        const auto describeNumber = [](const QJsonObject &attrs) {
            return describeApiBibleAnswer(answer("JHN.3", {para("p", {QJsonObject{{"name", "verse"}, {"attrs", attrs}}})}, 1));
        };
        QVERIFY(describeNumber({{"number", 16}}).contains("can't be read: a JSON number"));
        QVERIFY(describeNumber({{"style", "v"}}).contains("can't be read: missing"));
        QVERIFY(!describeApiBibleAnswer(answer("Secret words", {}, 1)).contains("Secret"));

        QCOMPARE(describeApiBibleAnswer("<html>Secret</html>"), "not JSON, 19 bytes");
        QCOMPARE(describeApiBibleAnswer(R"({"data":{"content":"Secret words"}})"), "data: content; content is a string of 12 characters");
        QCOMPARE(describeApiBibleAnswer(R"({"error":"Secret words","Secret words":1})"), "top level: ? error");
        QVERIFY(describeApiBibleAnswer(QByteArray(R"({"data":{"content":[)") + QByteArray(5000, '[') + QByteArray(5000, ']') + "]}}").size() < 800);
    }

    void breaksPoetryIntoLines()
    {
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("PSA.23", {para("d", {text("A Psalm of David.")}),
                              para("q1", {number("1", "PSA 23:1"), text("The LORD is my shepherd; \n ", "PSA.23.1")}),
                              para("q2", {text("I shall not want.", "PSA.23.1"), chars("qs", {text("Selah", "PSA.23.1")})}),
                              para("b", {}),
                              para("q1", {number("2", "PSA 23:2"), chars("wj", {text("He maketh me", "PSA.23.2")})}),
                              para("q2", {chars("wj", {text("to lie down", "PSA.23.2")})}),
                              para("m", {text("in green pastures:", "PSA.23.2")})}, 2),
            "PSA", 23);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 3);
        QCOMPARE(read.verses[0], (Verse{"PSA", 23, 0, 0, false, "A Psalm of David.", "A Psalm of David."}));
        QCOMPARE(read.verses[1].text, "The LORD is my shepherd; I shall not want. Selah");
        QCOMPARE(read.verses[1].markup, "The LORD is my shepherd;<br>I shall not want.<br>Selah");
        QCOMPARE(read.verses[1].paragraph, false);
        QCOMPARE(read.verses[2].markup, "<wj>He maketh me<br>to lie down</wj> in green pastures:");
    }

    void leavesOutHeadingsNotesAndNumbers()
    {
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("JHN.1", {para("zz-new", {text("Words before any verse")}), para("s1", {text("A Heading")}), para("r", {text("(Mark 1:1)")}),
                             para("p", {tag("chapter", "c", {text("1")}), number("1", "JHN 1:1"), text("In the", "JHN.1.1"),
                                        tag("note", "f", {chars("ft", {text("Or At", "JHN.1.1")})}),
                                        text(" beginning", "JHN.1.1")}),
                             para("s2", {text("Another Heading")}), para("qa", {text("ALEPH")}),
                             para("p", {text("was the Word.", "JHN.1.1")})}, 1),
            "JHN", 1);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 1);
        QCOMPARE(read.verses[0].text, "In the beginning was the Word.");
        QCOMPARE(read.verses[0].markup, "In the beginning was the Word.");
    }

    void joinsTheSplitPartsOfAVerse()
    {
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("GEN.2", {para("p", {number("4a", "GEN 2:4a"), text("These are the generations", "GEN.2.4a")}),
                             para("p", {number("4b", "GEN 2:4b"), text("in the day", "GEN.2.4b"), number("5", "GEN 2:5"),
                                        text("And every plant", "GEN.2.5")}),
                             // These words come after a later verse's number but name their own verse.
                             para("p", {text("that the LORD God made", "GEN.2.4b")})}, 3),
            "GEN", 2);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 2);
        QCOMPARE(read.verses[0], (Verse{"GEN", 2, 4, 4, true, "These are the generations in the day that the LORD God made",
                                        "These are the generations in the day that the LORD God made"}));
        QCOMPARE(read.verses[1], (Verse{"GEN", 2, 5, 5, false, "And every plant", "And every plant"}));
    }

    void readsMergedVerses_data()
    {
        QTest::addColumn<QString>("verseId");
        QTest::newRow("its first verse") << "ACT.1.2";
        QTest::newRow("a span") << "ACT.1.2-ACT.1.3";
        QTest::newRow("its second verse") << "ACT.1.3";
        QTest::newRow("none") << "";
    }
    void readsMergedVerses()
    {
        QFETCH(QString, verseId);
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("ACT.1", {para("p", {number("1", "ACT 1:1"), text("One.", "ACT.1.1"), number("2-3", "ACT 1:2-3"),
                                        text("Two and three.", verseId), number("4", "ACT 1:4"), text("Four.", "ACT.1.4")})}, 3),
            "ACT", 1);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 3);
        QCOMPARE(read.verses[1], (Verse{"ACT", 1, 2, 3, false, "Two and three.", "Two and three."}));
    }

    // BundledSource returns the same for a verse that the translation leaves out (Acts 8:37).
    void marksAnOmittedVerse()
    {
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("ACT.8", {para("p", {number("36", "ACT 8:36"), text("What doth hinder me?", "ACT.8.36"),
                                        number("38", "ACT 8:38"), text("And he commanded", "ACT.8.38"),
                                        number("39", "ACT 8:39"), number("40", "ACT 8:40"), text("But Philip", "ACT.8.40")})}, 4),
            "ACT", 8);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 5);
        QCOMPARE(read.verses[1], (Verse{"ACT", 8, 37, 37, false, {}, {}, true}));
        QCOMPARE(verse(read.verses, 39).missing, true);
        QCOMPARE(verse(read.verses, 40).missing, false);
    }

    // We don't know what API.Bible counts (#208), so a wrong count doesn't reject a chapter.
    void acceptsAnotherVerseCount()
    {
        const QJsonArray one{para("p", {number("1", "JHN 3:1"), text("There was a man", "JHN.3.1")})};
        const ApiBibleChapter read = parseApiBibleChapter(answer("JHN.3", one, 36), "JHN", 3);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 1);
        QCOMPARE(read.verseCount, 36);
    }

    void refusesAnAnswerItCantUse_data()
    {
        QTest::addColumn<QByteArray>("json");
        const QJsonArray whole{para("p", {number("1", "JHN 3:1"), text("There was a man", "JHN.3.1")})};
        QTest::newRow("nothing") << QByteArray();
        QTest::newRow("not JSON") << QByteArray("<html>Sign in to the Wi-Fi</html>");
        QTest::newRow("cut off") << answer("JHN.3", whole, 1).chopped(40);
        QTest::newRow("no data") << QByteArray("{}");
        QTest::newRow("no verses") << answer("JHN.3", {}, 0);
        QTest::newRow("only a heading") << answer("JHN.3", {para("s", {text("Heading")})}, 0);
        QTest::newRow("another chapter") << answer("JHN.4", whole, 1);
        QTest::newRow("a wrong verse number")
            << answer("JHN.3", {para("p", {number("x", "JHN 3:x"), text("There was a man")})}, 1);
        QTest::newRow("a huge verse number")
            << answer("JHN.3", {para("p", {number("1", "JHN 3:1"), text("There"), number("2000000000", "JHN 3:2000000000"),
                                           text("was")})}, 2);
        QTest::newRow("text, not content blocks") << QByteArray(R"({"data":{"id":"JHN.3","content":"[1] There was"}})");
    }
    void refusesAnAnswerItCantUse()
    {
        QFETCH(QByteArray, json);
        const ApiBibleChapter read = parseApiBibleChapter(json, "JHN", 3);
        QVERIFY(!read.ok());
        QVERIFY(read.verses.isEmpty());
        QVERIFY2(!read.error.contains("man"), qPrintable(read.error));   // never the text: errors are logged
    }

    void findsThePsalmTitleByItsStyle()
    {
        const ApiBibleChapter read = parseApiBibleChapter(
            answer("PSA.3", {para("d", {text("A Psalm of ", "PSA.3.1"), chars("zz-new", {text("David.", "PSA.3.1")})}),
                             para("q1", {number("1", "PSA 3:1"), text("LORD, how are they increased", "PSA.3.1")})}, 1),
            "PSA", 3);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses.size(), 2);
        QCOMPARE(read.verses[0].text, "A Psalm of David.");
        QCOMPARE(read.verses[1].text, "LORD, how are they increased");
    }

    void listsTheBibles()
    {
        const ApiBibleList list = parseApiBibleList(R"({"data":[
            {"id":"de4e12af7f28f599-02","abbreviation":"engKJV","abbreviationLocal":"KJV","name":"King James (Authorised) Version",
             "nameLocal":"King James Version","copyright":" PUBLIC DOMAIN\n"},
            {"id":"9879dbb7cfe39e4d-04","abbreviation":"WEB","name":"World English Bible"},
            {"abbreviation":"NOID","name":"No id"}, {"id":"1","name":"No abbreviation"}, {"id":"2","abbreviation":"NN"}, 7]})");
        QVERIFY2(list.ok(), qPrintable(list.error));
        const QList<ApiBible> expected{{"de4e12af7f28f599-02", "KJV", "King James Version", "PUBLIC DOMAIN"},
                                       {"9879dbb7cfe39e4d-04", "WEB", "World English Bible", {}}};
        QCOMPARE(list.bibles, expected);
        QCOMPARE(list.skipped, 4);
    }

    void refusesAListItCantRead()
    {
        for (const QByteArray &json : {QByteArray(), QByteArray("<html>"), QByteArray("{}"), QByteArray(R"({"data":{}})")}) {
            const ApiBibleList list = parseApiBibleList(json);
            QVERIFY(!list.ok());
            QVERIFY(list.bibles.isEmpty());
        }
        QVERIFY(parseApiBibleList(R"({"data":[]})").ok());   // a key with no Bible in this language
    }
};

QTEST_GUILESS_MAIN(ApiBibleTest)
#include "tst_apibible.moc"
