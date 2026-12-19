#include "deck/zipreader.h"
#include "syntheticdeck.h"

#include <QDir>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <functional>

using namespace visualis;
namespace zf = visualis::zipformat;

namespace {

void set16(QByteArray &zip, qsizetype at, quint16 value) { qToLittleEndian(value, zip.data() + at); }
void set32(QByteArray &zip, qsizetype at, quint32 value) { qToLittleEndian(value, zip.data() + at); }

// Builds a raw deflate stream by hand with the fixed Huffman codes (RFC 1951, 3.2.6): `text` as
// literals, then `matches` copies of 258 bytes from one byte back, then the end of the block.
// `text` must be ASCII, because every ASCII literal code is 8 bits.
QByteArray deflateByHand(const QByteArray &text, int matches)
{
    QByteArray out;
    quint32 bits = 0;
    int count = 0;
    const auto put = [&](quint32 value, int length) {   // deflate packs bits from the low end of each byte
        bits |= value << count;
        count += length;
        for (; count >= 8; count -= 8, bits >>= 8)
            out += char(bits & 0xff);
    };
    const auto code = [&](quint32 huffman, int length) {   // Huffman codes go most significant bit first
        for (int bit = length - 1; bit >= 0; --bit)
            put((huffman >> bit) & 1, 1);
    };
    put(1, 1);   // the last block
    put(1, 2);   // fixed codes
    for (const char c : text)
        code(0x30 + quint8(c), 8);
    for (int i = 0; i < matches; ++i) {
        code(0xc5, 8);   // length 258
        code(0, 5);      // distance 1
    }
    code(0, 7);   // end of block
    if (count > 0)
        put(0, 8 - count);
    return out;
}

} // namespace

Q_DECLARE_METATYPE(std::function<void(QByteArray &)>)

// Tests reading zip entries without trusting the sizes the zip states (#488).
class ZipReaderTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_zips = 0;

    QString zip(const QMap<QString, QByteArray> &entries, bool compress = true)
    {
        const QString path = m_dir.filePath(QString("zip%1.zip").arg(++m_zips));
        if (!syntheticdeck::write(path, entries, compress))
            qFatal("couldn't write the synthetic zip");
        return path;
    }

    static QByteArray contents(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    static void overwrite(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(bytes), bytes.size());
    }

    // Writes a zip whose one entry, "a.xml", holds `deflated` as its deflate stream: stores a
    // placeholder, then writes the stream over it and marks the entry deflated.
    QString deflatedEntry(const QByteArray &deflated)
    {
        const QByteArray placeholder(deflated.size(), 'x');
        const QString path = zip({{"a.xml", placeholder}}, false);
        QByteArray bytes = contents(path);
        bytes.replace(bytes.indexOf(placeholder), deflated.size(), deflated);
        set16(bytes, syntheticdeck::headerOf(bytes, "a.xml", true) + zf::local::kMethod, zf::kDeflated);
        set16(bytes, syntheticdeck::headerOf(bytes, "a.xml", false) + zf::central::kMethod, zf::kDeflated);
        overwrite(path, bytes);
        return path;
    }

    // Checks every entry's CRC and the headers with the system's unzip, an independent reader.
    static void verifyWithUnzip(const QString &path)
    {
        const QString unzip = QStandardPaths::findExecutable("unzip");
        if (unzip.isEmpty())
            return;   // the checks above still ran
        QProcess process;
        process.start(unzip, {"-tq", path});
        QVERIFY(process.waitForFinished(30000));
        QVERIFY2(process.exitCode() == 0, process.readAllStandardOutput() + process.readAllStandardError());
    }

private slots:
    void anEntryReadsBackItsBytes_data()
    {
        QTest::addColumn<bool>("compress");
        QTest::newRow("deflated") << true;
        QTest::newRow("stored") << false;
    }

    void anEntryReadsBackItsBytes()
    {
        QFETCH(bool, compress);
        const QByteArray text = QByteArray("<p:sld>").repeated(1000);
        ZipReader reader(zip({{"ppt/slides/slide1.xml", text}, {"[Content_Types].xml", "<Types/>"}}, compress));
        QCOMPARE(reader.names(), (QStringList{"[Content_Types].xml", "ppt/slides/slide1.xml"}));
        QCOMPARE(reader.read("ppt/slides/slide1.xml", text.size()), text);
        QCOMPARE(reader.read("[Content_Types].xml", 1000), QByteArray("<Types/>"));
        QVERIFY(reader.read("ppt/slides/slide2.xml", 1000).isEmpty());
    }

    // #518: the font check reads only the header at the start of a large embedded font.
    void theStartOfAnEntryReadsWithoutTheRest_data()
    {
        QTest::addColumn<bool>("compress");
        QTest::newRow("deflated") << true;
        QTest::newRow("stored") << false;
    }

    void theStartOfAnEntryReadsWithoutTheRest()
    {
        QFETCH(bool, compress);
        QByteArray font;   // doesn't deflate much, as font data doesn't
        for (quint32 x = 1; font.size() < 1000000;) {
            x = x * 1103515245 + 12345;
            font += char(x >> 16);
        }
        ZipReader reader(zip({{"ppt/fonts/font1.fntdata", font}, {"short.xml", "<a/>"}}, compress));
        QCOMPARE(reader.readStart("ppt/fonts/font1.fntdata", 1000), font.first(1000));
        QVERIFY2(reader.bytesRead() < 100000, QByteArray::number(reader.bytesRead()));
        QCOMPARE(reader.readStart("short.xml", 1000), QByteArray("<a/>"));
        QVERIFY(reader.readStart("missing.xml", 1000).isEmpty());
    }

    void theStartOfADamagedStreamReadsEmpty()
    {
        QVERIFY(ZipReader(deflatedEntry("not deflate at all")).readStart("a.xml", 1000).isEmpty());
        const std::atomic_bool cancel = true;
        QVERIFY(ZipReader(zip({{"a.xml", "<a/>"}})).readStart("a.xml", 1000, &cancel).isEmpty());
    }

    // The cap is exact to the byte, whatever size the headers state.
    void anEntryOverTheCapReadsEmptyWhateverSizeItStates()
    {
        const QByteArray text(10000, 'a');
        const QString path = zip({{"a.xml", text}});
        QByteArray bytes = contents(path);
        set32(bytes, syntheticdeck::headerOf(bytes, "a.xml", true) + zf::local::kUncompressedSize, 100);
        set32(bytes, syntheticdeck::headerOf(bytes, "a.xml", false) + zf::central::kUncompressedSize, 100);
        overwrite(path, bytes);
        ZipReader reader(path);
        QCOMPARE(reader.read("a.xml", 10000), text);
        QVERIFY(reader.read("a.xml", 9999).isEmpty());
        QVERIFY(reader.read("a.xml", 100).isEmpty());
    }

    // It counts what it inflates, even for an entry it then rejects, so a caller can limit its total work.
    void bytesReadCountsWhatWasReadAndInflated()
    {
        const QString path = zip({{"a.xml", QByteArray(10000, 'a')}, {"b.xml", QByteArray(300, 'b')}});
        const QByteArray bytes = contents(path);
        const auto compressed = [&](const QByteArray &name) {
            return qFromLittleEndian<quint32>(bytes.constData() + syntheticdeck::headerOf(bytes, name, false)
                                              + zf::central::kCompressedSize);
        };
        ZipReader reader(path);
        QCOMPARE(reader.bytesRead(), 0);
        QVERIFY(reader.read("a.xml", 9999).isEmpty());
        const qint64 a = compressed("a.xml") + 10000;   // inflated up to one byte past the cap
        QCOMPARE(reader.bytesRead(), a);
        QCOMPARE(reader.read("b.xml", 1000).size(), 300);
        QCOMPARE(reader.bytesRead(), a + compressed("b.xml") + 300);
        QVERIFY(reader.read("c.xml", 1000).isEmpty());
        QCOMPARE(reader.bytesRead(), a + compressed("b.xml") + 300);
    }

    // zlib stops at the end of the stream and ignores what follows, so a short part can carry up
    // to the cap of junk. Reading the junk still counts (#488 review).
    void bytesReadCountsJunkAfterTheStream()
    {
        const QByteArray deflated = deflateByHand("<a/>", 0) + QByteArray(5000, 'j');
        ZipReader reader(deflatedEntry(deflated));
        QCOMPARE(reader.read("a.xml", 10000), QByteArray("<a/>"));
        QCOMPARE(reader.bytesRead(), deflated.size() + 4);
    }

    // A file shorter than the end record can't be a zip, even when it ends in the record's signature.
    void aFileShorterThanTheEndRecordHasNoEntries()
    {
        char signature[4];
        qToLittleEndian(zf::end::kSignature, signature);
        for (const qsizetype size : {4, 21}) {
            const QString path = m_dir.filePath(QString("short%1.zip").arg(size));
            overwrite(path, QByteArray(size - 4, '\0') + QByteArray(signature, 4));
            QVERIFY(ZipReader(path).names().isEmpty());
        }
    }

    // The end record's signature can appear in the zip's comment; only a match with room for the
    // whole record counts.
    void aCommentEndingInTheEndSignatureStillReads()
    {
        const QString path = zip({{"a.xml", "<a/>"}});
        QByteArray bytes = contents(path);
        char signature[4];
        qToLittleEndian(zf::end::kSignature, signature);
        set16(bytes, bytes.size() - zf::end::kSize + zf::end::kCommentLength, 4);
        bytes.append(signature, 4);
        overwrite(path, bytes);
        QCOMPARE(ZipReader(path).read("a.xml", 1000), QByteArray("<a/>"));
    }

    void aStoredEntryOverTheCapReadsEmpty()
    {
        ZipReader reader(zip({{"a.xml", QByteArray(10000, 'a')}}, false));
        QVERIFY(reader.read("a.xml", 9999).isEmpty());
    }

    // This stream's output passes 64 KB inside its last match, and that match's codes end in the
    // stream's last byte. zlib then has all the input but has not yet written all the output. A
    // loop that refills input whenever zlib has none would mistake this for a stream that ends
    // early (#488 review).
    void aStreamWhoseInputRunsOutBeforeItsOutputIsRead()
    {
        // The alignment needs a match count congruent to 246 mod 8 and 2068 to 2326 bytes of text.
        const QByteArray text = QByteArray("<p:sld/>").leftJustified(2200, ' ');
        const QByteArray deflated = deflateByHand(text, 246);
        const QByteArray expected = text + QByteArray(246 * 258, ' ');
        QCOMPARE(inflateCapped(deflated, expected.size()), expected);

        QCOMPARE(ZipReader(deflatedEntry(deflated)).read("a.xml", expected.size()), expected);
    }

    void aStreamCutShortReadsEmpty()
    {
        const QByteArray deflated = deflateByHand("hello", 10);
        QCOMPARE(inflateCapped(deflated, 10000).size(), 5 + 10 * 258);
        QVERIFY(inflateCapped(deflated.chopped(1), 10000).isEmpty());
        QVERIFY(inflateCapped(QByteArray(), 10000).isEmpty());
        QVERIFY(inflateCapped("not deflate at all", 10000).isEmpty());
    }

    void aCancelledReadIsEmpty()
    {
        ZipReader reader(zip({{"a.xml", "<a/>"}}));
        const std::atomic_bool cancel = true;
        QVERIFY(reader.read("a.xml", 1000, &cancel).isEmpty());
        QVERIFY(inflateCapped(deflateByHand("hello", 1), 1000, &cancel).isEmpty());
    }

    // #518: the import retries a deck whose embedded fonts crash LibreOffice, with its work copy's
    // presentation.xml changed. Every other entry keeps its bytes.
    void replacingAnEntryKeepsTheOthers_data()
    {
        QTest::addColumn<bool>("compress");
        QTest::newRow("deflated") << true;
        QTest::newRow("stored") << false;
    }

    void replacingAnEntryKeepsTheOthers()
    {
        QFETCH(bool, compress);
        const QByteArray slide = QByteArray("<p:sld/>").repeated(1000);
        const QByteArray font(300000, 'f');
        const QString path = zip({{"ppt/presentation.xml", "<p:presentation embedTrueTypeFonts=\"1\"/>"},
                                  {"ppt/slides/slide1.xml", slide},
                                  {"ppt/fonts/font1.fntdata", font}},
                                 compress);
        QCOMPARE(replaceZipEntry(path, "ppt/presentation.xml", "<p:presentation/>"), QString());
        ZipReader reader(path);
        QCOMPARE(reader.names(), (QStringList{"ppt/fonts/font1.fntdata", "ppt/presentation.xml", "ppt/slides/slide1.xml"}));
        QCOMPARE(reader.read("ppt/presentation.xml", 1000), QByteArray("<p:presentation/>"));
        QCOMPARE(reader.read("ppt/slides/slide1.xml", 1000000), slide);
        QCOMPARE(reader.read("ppt/fonts/font1.fntdata", 1000000), font);
        verifyWithUnzip(path);
    }

    // Some zip writers put each entry's sizes after its data. The new zip states them up front.
    void anEntryWithItsSizesAfterItsDataIsCopied()
    {
        const QByteArray b = QByteArray("<b/>").repeated(100);
        const QString path = zip({{"a.xml", "<a/>"}, {"b.xml", b}, {"c.xml", "<c/>"}});
        // Rewrite b.xml as streaming writers do: no CRC or sizes in its local header, and a signed
        // data descriptor holding them after its data. Later offsets move by the descriptor's size.
        QByteArray bytes = contents(path);
        const qsizetype local = syntheticdeck::headerOf(bytes, "b.xml", true);
        const char *central = bytes.constData() + syntheticdeck::headerOf(bytes, "b.xml", false);
        const quint32 crc = qFromLittleEndian<quint32>(central + zf::central::kCrc);
        const quint32 compressed = qFromLittleEndian<quint32>(central + zf::central::kCompressedSize);
        const quint32 uncompressed = qFromLittleEndian<quint32>(central + zf::central::kUncompressedSize);
        QByteArray descriptor(16, '\0');
        set32(descriptor, 0, 0x08074b50);
        set32(descriptor, 4, crc);
        set32(descriptor, 8, compressed);
        set32(descriptor, 12, uncompressed);
        const qsizetype dataEnd = local + zf::local::kSize
                                  + qFromLittleEndian<quint16>(bytes.constData() + local + zf::local::kNameLength)
                                  + qFromLittleEndian<quint16>(bytes.constData() + local + zf::local::kExtraLength) + compressed;
        bytes.insert(dataEnd, descriptor);
        set16(bytes, local + zf::local::kFlags, zf::kSizesAfter);
        for (const int field : {zf::local::kCrc, zf::local::kCompressedSize, zf::local::kUncompressedSize})
            set32(bytes, local + field, 0);
        set16(bytes, syntheticdeck::headerOf(bytes, "b.xml", false) + zf::central::kFlags, zf::kSizesAfter);
        const qsizetype cCentral = syntheticdeck::headerOf(bytes, "c.xml", false);
        set32(bytes, cCentral + zf::central::kLocalHeaderOffset,
              qFromLittleEndian<quint32>(bytes.constData() + cCentral + zf::central::kLocalHeaderOffset) + 16);
        const qsizetype end = bytes.size() - zf::end::kSize;   // the zip has no comment
        set32(bytes, end + zf::end::kDirectoryOffset, qFromLittleEndian<quint32>(bytes.constData() + end + zf::end::kDirectoryOffset) + 16);
        overwrite(path, bytes);
        verifyWithUnzip(path);   // so the layout is one a real reader accepts
        QCOMPARE(ZipReader(path).read("c.xml", 1000), QByteArray("<c/>"));

        QCOMPARE(replaceZipEntry(path, "a.xml", "<new/>"), QString());
        const QByteArray replaced = contents(path);
        QCOMPARE(qFromLittleEndian<quint16>(replaced.constData() + syntheticdeck::headerOf(replaced, "b.xml", false)
                                            + zf::central::kFlags), 0);
        QCOMPARE(replaced.indexOf(descriptor.first(4)), -1);   // the descriptor isn't copied
        ZipReader reader(path);
        QCOMPARE(reader.read("a.xml", 1000), QByteArray("<new/>"));
        QCOMPARE(reader.read("b.xml", 1000), b);
        QCOMPARE(reader.read("c.xml", 1000), QByteArray("<c/>"));
        verifyWithUnzip(path);
    }

    // A crafted zip can list one entry's data many times. Copying each would write far more than
    // the zip holds, so the rewrite stops once it passes the input's size.
    void entriesThatShareTheirDataArentCopiedOverAndOver()
    {
        const QString path = zip({{"a.xml", QByteArray(10000, 'a')}, {"b.xml", "<b/>"}}, false);
        QByteArray bytes = contents(path);
        const qsizetype record = syntheticdeck::headerOf(bytes, "a.xml", false);
        const qsizetype recordSize = zf::central::kSize + 5;   // the name, and no extra field or comment
        const QByteArray copy = bytes.mid(record, recordSize);
        for (int i = 0; i < 10; ++i)
            bytes.insert(record + recordSize, copy);
        const qsizetype end = bytes.size() - zf::end::kSize;
        set16(bytes, end + 8, 12);    // the entries on this disk
        set16(bytes, end + 10, 12);   // all the entries
        set32(bytes, end + zf::end::kDirectorySize, qFromLittleEndian<quint32>(bytes.constData() + end + zf::end::kDirectorySize)
                                                        + 10 * recordSize);
        overwrite(path, bytes);
        QCOMPARE(ZipReader(path).read("a.xml", 100000), QByteArray(10000, 'a'));   // still a zip

        QVERIFY(!replaceZipEntry(path, "b.xml", "<new/>").isEmpty());
        QCOMPARE(contents(path), bytes);
    }

    // A zip it can't rewrite stays as it was.
    void aZipThatCantBeRewrittenIsLeftAlone_data()
    {
        using Damage = std::function<void(QByteArray &)>;
        QTest::addColumn<Damage>("damage");
        QTest::addColumn<QString>("entry");
        const auto central = [](const QByteArray &zip) { return syntheticdeck::headerOf(zip, "a.xml", false); };
        QTest::newRow("no such entry") << Damage([](QByteArray &) {}) << "c.xml";
        QTest::newRow("not a zip") << Damage([](QByteArray &zip) { zip = "not a zip"; }) << "a.xml";
        QTest::newRow("Zip64")
            << Damage([=](QByteArray &zip) { set32(zip, central(zip) + zf::central::kCompressedSize, 0xffffffff); }) << "b.xml";
        QTest::newRow("entry not at a local header")
            << Damage([=](QByteArray &zip) { set32(zip, central(zip) + zf::central::kLocalHeaderOffset, 1); }) << "b.xml";
        QTest::newRow("entry longer than the file")
            << Damage([=](QByteArray &zip) { set32(zip, central(zip) + zf::central::kCompressedSize, 0x00ffffff); }) << "b.xml";
    }

    void aZipThatCantBeRewrittenIsLeftAlone()
    {
        using Damage = std::function<void(QByteArray &)>;
        QFETCH(Damage, damage);
        QFETCH(QString, entry);
        const QString path = zip({{"a.xml", "<a/>"}, {"b.xml", "<b/>"}});
        QByteArray bytes = contents(path);
        damage(bytes);
        overwrite(path, bytes);
        QVERIFY(!replaceZipEntry(path, entry, "<new/>").isEmpty());
        QCOMPARE(contents(path), bytes);
        QCOMPARE(QDir(m_dir.path()).entryList(QDir::Files | QDir::Hidden).filter(QFileInfo(path).fileName()),
                 QStringList{QFileInfo(path).fileName()});
    }

    // A damaged zip reads as no entries, or as entries that read empty. It never causes a crash
    // or a read past the end of the file. The asan preset checks for the read past the end.
    void aDamagedZipFailsSoft_data()
    {
        using Damage = std::function<void(QByteArray &)>;
        QTest::addColumn<Damage>("damage");
        QTest::addColumn<bool>("listed");   // whether the entry is still listed

        const auto end = [](const QByteArray &zip) {
            char signature[4];
            qToLittleEndian(zf::end::kSignature, signature);
            return zip.lastIndexOf(QByteArrayView(signature, 4));
        };
        const auto central = [](const QByteArray &zip) { return syntheticdeck::headerOf(zip, "a.xml", false); };
        QTest::newRow("cut in half") << Damage([](QByteArray &zip) { zip.truncate(zip.size() / 2); }) << false;
        QTest::newRow("directory past the end")
            << Damage([=](QByteArray &zip) { set32(zip, end(zip) + zf::end::kDirectoryOffset, 0xfffffff0); }) << false;
        QTest::newRow("directory longer than the file")
            << Damage([=](QByteArray &zip) { set32(zip, end(zip) + zf::end::kDirectorySize, 0x00ffffff); }) << false;
        QTest::newRow("name past the directory")
            << Damage([=](QByteArray &zip) { set16(zip, central(zip) + zf::central::kNameLength, 0xffff); }) << false;
        QTest::newRow("encrypted")
            << Damage([=](QByteArray &zip) { set16(zip, central(zip) + zf::central::kFlags, zf::kEncrypted); }) << false;
        QTest::newRow("compressed some other way")
            << Damage([=](QByteArray &zip) { set16(zip, central(zip) + zf::central::kMethod, 12); }) << false;
        QTest::newRow("Zip64")
            << Damage([=](QByteArray &zip) { set32(zip, central(zip) + zf::central::kCompressedSize, 0xffffffff); }) << false;
        QTest::newRow("entry past the end")
            << Damage([=](QByteArray &zip) { set32(zip, central(zip) + zf::central::kLocalHeaderOffset, 0x7ffffff0); }) << true;
        QTest::newRow("entry not at a local header")
            << Damage([=](QByteArray &zip) { set32(zip, central(zip) + zf::central::kLocalHeaderOffset, 1); }) << true;
        QTest::newRow("stream cut short")
            << Damage([=](QByteArray &zip) { set32(zip, central(zip) + zf::central::kCompressedSize, 4); }) << true;
        QTest::newRow("entry longer than the file")
            << Damage([=](QByteArray &zip) { set32(zip, central(zip) + zf::central::kCompressedSize, 0x00ffffff); }) << true;
    }

    void aDamagedZipFailsSoft()
    {
        using Damage = std::function<void(QByteArray &)>;
        QFETCH(Damage, damage);
        QFETCH(bool, listed);
        const QByteArray text = QByteArray("<p:sld/>").repeated(100);
        const QString path = zip({{"a.xml", text}});
        QCOMPARE(ZipReader(path).read("a.xml", 1000000), text);   // so the damage is what fails it

        QByteArray bytes = contents(path);
        damage(bytes);
        overwrite(path, bytes);
        ZipReader reader(path);
        QCOMPARE(reader.names(), listed ? QStringList{"a.xml"} : QStringList());
        QVERIFY(reader.read("a.xml", 1000000).isEmpty());
    }
};

QTEST_GUILESS_MAIN(ZipReaderTest)
#include "tst_zipreader.moc"
