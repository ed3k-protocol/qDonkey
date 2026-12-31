/// @file tst_FileLists.cpp
/// @brief The type filter (FileTypes) and the merge of search rows (core/utils/SearchMerge.h).

#include "core/FileTypes.h"
#include "core/Format.h"

#include "models/RowModel.h"
#include "utils/SearchMerge.h"
#include "utils/SmileyCodes.h"

#include <QStringEncoder>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

using namespace qdonkey;
using eMule::SearchMergeRow;

namespace {

constexpr qint64 kSize = 700'000'000;

SearchMergeRow row(SearchMergeRow::Kind kind, const char* name, const QString& md4 = {}, qint64 size = kSize)
{
    SearchMergeRow r;
    r.kind = kind;
    r.size = size;
    r.name = QString::fromLatin1(name);
    r.md4 = md4;
    return r;
}

} // namespace

class tst_FileLists : public QObject {
    Q_OBJECT

private slots:
    // one row that climbs is one change; the list ends up in the new order whatever moved
    void reorderedRows()
    {
        const auto rows = [](const QString& keys) {
            QCborArray a;
            for (const QChar c : keys)
                a.append(QCborMap{{QStringLiteral("k"), QString(c)}});
            return a;
        };
        qdonkey::RowModel model(QStringLiteral("k"), {QStringLiteral("k")});
        const auto shown = [&model] {
            QString s;
            for (int i = 0; i < model.count(); ++i) {
                s += model.get(i).value(QStringLiteral("k")).toString();
                if (model.indexOf(s.last(1)) != i)
                    return QStringLiteral("bad index");
            }
            return s;
        };
        model.setRows(rows(QStringLiteral("abcdefgh")));
        QSignalSpy in(&model, &QAbstractItemModel::rowsInserted), out(&model, &QAbstractItemModel::rowsRemoved);
        model.setRows(rows(QStringLiteral("bcdefgah")));
        QCOMPARE(shown(), QStringLiteral("bcdefgah"));
        QCOMPARE(in.count(), 1);
        QCOMPARE(out.count(), 1);
        for (const char* next : {"habcdefg", "gfedcbah", "axbyczdeh", "hedcb", "bcdeh"}) {
            model.setRows(rows(QString::fromLatin1(next)));
            QCOMPARE(shown(), QString::fromLatin1(next));
        }
    }

    void videoAndAudioFirst()
    {
        const QVariantList c = FileTypes::choices();
        QCOMPARE(c.size(), 9);
        QCOMPARE(c.at(0).toMap().value(QStringLiteral("key")).toString(), QString());
        QCOMPARE(c.at(1).toMap().value(QStringLiteral("key")).toString(), QStringLiteral("Video"));
        QCOMPARE(c.at(2).toMap().value(QStringLiteral("key")).toString(), QStringLiteral("Audio"));
    }

    void types()
    {
        const auto fits = [](const char* key, const char* name, const char* core = "") {
            return FileTypes::matches(QString::fromLatin1(key), QString::fromLatin1(name), QString::fromLatin1(core));
        };
        QVERIFY(fits("", "anything"));
        QVERIFY(fits("Video", "a.MKV"));
        QVERIFY(!fits("Audio", "a.mkv"));
        QVERIFY(fits("Audio", "a.flac"));
        // the core's word wins, but its "Pro" holds archives and CD images too
        QVERIFY(fits("Video", "noextension", "Video"));
        QVERIFY(fits("Arc", "a.rar", "Pro"));
        QVERIFY(!fits("Pro", "a.rar", "Pro"));
        QVERIFY(fits("Iso", "a.iso", "Pro"));
        QVERIFY(fits("Pro", "a.exe", "Pro"));
        QVERIFY(!fits("Video", "noextension"));
    }

    void viewers()
    {
        const auto viewer = [](const char* name) { return FileTypes::viewer(QString::fromLatin1(name)); };
        for (const char* n : {"readme.nfo", "a.TXT", "FILE_ID.DIZ", "list.m3u", "disc.cue", "a.srt", "data.json", "x.xml",
                              "page.html", "main.cpp", "README", "sums.sfv", "notes.md", "conf.yaml", "patch.diff"})
            QCOMPARE(viewer(n), QStringLiteral("text"));
        QCOMPARE(viewer("clip.mkv"), QStringLiteral("video"));
        QCOMPARE(viewer("song.flac"), QStringLiteral("audio"));
        QCOMPARE(viewer("a.heic"), QStringLiteral("image"));
        QCOMPARE(viewer("a.svg"), QStringLiteral("image"));
        for (const char* n : {"book.pdf", "a.docx", "setup.exe", "a.rar", "letter.rtf", "disc.iso", "a.epub", "noextension", "x.unknown"})
            QCOMPARE(viewer(n), QStringLiteral("other"));
    }

    void texts()
    {
        const QString want = QStringLiteral("äöü €");
        QCOMPARE(FileTypes::decodeText(want.toUtf8()), want);
        QCOMPARE(FileTypes::decodeText("\xEF\xBB\xBF" + want.toUtf8()), want);
        QCOMPARE(FileTypes::decodeText(want.toUtf8().chopped(1)), QStringLiteral("äöü "));   // cut within a character
        QCOMPARE(FileTypes::decodeText("\xE4\xF6\xFC"), QStringLiteral("äöü"));             // Latin-1
        for (const auto enc : {QStringConverter::Utf16LE, QStringConverter::Utf16BE}) {
            QStringEncoder e(enc, QStringConverter::Flag::WriteBom);
            QCOMPARE(FileTypes::decodeText(e.encode(want)), want);
        }
    }

    // find in a chat: which messages, and their text marked without ever being markup
    void findInChat()
    {
        RowModel m(QStringLiteral("id"), {QStringLiteral("id"), QStringLiteral("text")});
        const auto post = [&m](const char* id, const char* text, const char* nick, bool mine, bool retracted, const char* file) {
            m.appendRow(QCborMap{{QStringLiteral("id"), QString::fromUtf8(id)}, {QStringLiteral("text"), QString::fromUtf8(text)},
                                 {QStringLiteral("nick"), QString::fromUtf8(nick)}, {QStringLiteral("mine"), mine},
                                 {QStringLiteral("retracted"), retracted},
                                 {QStringLiteral("media"), QCborMap{{QStringLiteral("name"), QString::fromUtf8(file)}}}});
        };
        post("a", "Hello Bob", "ann", false, false, "");
        post("b", "hi", "bob", false, false, "");
        post("c", "hi", "bob", true, false, "");        // own: its nick isn't shown
        post("d", "bob", "ann", false, true, "");       // deleted
        post("e", "", "ann", false, false, "BOB.txt");
        QCOMPARE(m.keysWithText(QStringLiteral("bob")), (QStringList{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("e")}));
        QVERIFY(m.keysWithText({}).isEmpty());

        QVERIFY(Format::marked(QStringLiteral("abc"), QStringLiteral("x"), false).isEmpty());
        QVERIFY(Format::marked(QStringLiteral("abc"), {}, false).isEmpty());
        const QString html = Format::marked(QStringLiteral("<img src='http://x/a'> A&a"), QStringLiteral("a"), true);
        QVERIFY(!html.contains(QStringLiteral("<img")));
        QVERIFY(html.contains(QStringLiteral("&amp;")));
        QCOMPARE(html.count(QStringLiteral("<span")), 3);
    }

    // the desktop's smiley codes as emoji, by the same rules
    void smileys()
    {
        QCOMPARE(Format::smiled(QStringLiteral("hi :-D")), QStringLiteral("hi 😄"));
        QCOMPARE(Format::smiled(QStringLiteral("LOL\n:\u2019( >_>")), QStringLiteral("😄\n😢 😒"));
        for (const char* same : {"a:/b", "hi:)", ":)x", "http://x/a", "<b>&</b>", ""})
            QCOMPARE(Format::smiled(QString::fromUtf8(same)), QString::fromUtf8(same));
        // every code the desktop draws has its emoji
        for (const auto& c : eMule::SmileyCodes::all()) {
            const QString code = QString::fromLatin1(c.code);
            QVERIFY2(Format::smiled(code) != code, c.code);
        }
        // found next to a smiley, and the code itself as typed
        QVERIFY(Format::marked(QStringLiteral("hello :-D"), QStringLiteral("hello"), false).contains(QStringLiteral("😄")));
        QVERIFY(Format::marked(QStringLiteral("hello :-D"), QStringLiteral(":-D"), false).contains(QStringLiteral(":-D</span>")));
    }

    void merge()
    {
        using Kind = SearchMergeRow::Kind;
        const QString md4(32, u'A');
        const std::vector<SearchMergeRow> rows{
            row(Kind::Ed2k, "Totally different.avi", md4.toLower()),       // 0: same MD4 as 1
            row(Kind::Ed3k, "Some Movie 2024 1080p.mkv", md4),             // 1
            row(Kind::Torrent, "Some.Movie.2024.1080p.mkv"),               // 2: like 1
            row(Kind::Torrent, "Some.Movie.2024.1080p.mkv", {}, kSize + 1),// 3: another size
            row(Kind::Other, "Some Movie 2024 1080p.mkv"),                 // 4: Usenet
        };
        const std::vector<int> all{1, -1, 1, -1, -1};
        QVERIFY(eMule::mergeSearchRows(rows, true, true) == all);
        const std::vector<int> noTorrents{1, -1, -1, -1, -1};
        QVERIFY(eMule::mergeSearchRows(rows, true, false) == noTorrents);
        const std::vector<int> noEd2k{-1, -1, 1, -1, -1};
        QVERIFY(eMule::mergeSearchRows(rows, false, true) == noEd2k);
    }
};

QTEST_GUILESS_MAIN(tst_FileLists)
#include "tst_FileLists.moc"
