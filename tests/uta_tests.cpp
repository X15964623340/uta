#include <QDir>
#include <QSettings>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include "alignments.h"
#include "annotate.h"
#include "annotations.h"
#include "backend.h"
#include "lyrics.h"
#include "song.h"
#include "stt.h"
#include "theme.h"
#include "translator.h"
#include "voice.h"

class UtaTests : public QObject {
    Q_OBJECT

private slots:
    void lyricsReadTimestampsAndMetadata()
    {
        QString title, artist;
        const auto lines = Lyrics::parse("[ti:はじめての歌]\n[ar:uta]\n[00:12.34]{歌|うた}を\n[01:02.50]second\n",
                                         &title, &artist);
        QCOMPARE(title, QString("はじめての歌"));
        QCOMPARE(artist, QString("uta"));
        QCOMPARE(lines.size(), 2);
        QCOMPARE(lines.at(0).time, qint64(12340));
        QCOMPARE(lines.at(0).text, QString("{歌|うた}を"));
        QCOMPARE(lines.at(1).time, qint64(62500));
    }

    void lyricsTakeSeveralStampsAndOffset()
    {
        const auto lines = Lyrics::parse("[00:10.00][00:20.00]同じ歌詞\n[offset:500]\n[00:05.00]あと\n");
        QCOMPARE(lines.size(), 3);
        // Sorted after the offset, which moves the 5s line in front of both.
        QCOMPARE(lines.at(0).time, qint64(5500));
        QCOMPARE(lines.at(0).text, QString("あと"));
        QCOMPARE(lines.at(1).time, qint64(10500));
        QCOMPARE(lines.at(2).time, qint64(20500));
    }

    void lyricsFindTheLinePlaying()
    {
        const auto lines = Lyrics::parse("[00:00.00]a\n[00:10.00]b\n[00:20.00]c\n");
        QCOMPARE(Lyrics::indexAt(lines, 0), 0);
        QCOMPARE(Lyrics::indexAt(lines, 9999), 0);
        QCOMPARE(Lyrics::indexAt(lines, 10000), 1);
        QCOMPARE(Lyrics::indexAt(lines, 25000), 2);
    }

    void runsSplitReadingsFromPlainText()
    {
        const auto runs = Lyrics::runs("{窓|まど}の{外|そと}は");
        QCOMPARE(runs.size(), 4);
        QCOMPARE(runs.at(0).toMap().value("text").toString(), QString("窓"));
        QCOMPARE(runs.at(0).toMap().value("reading").toString(), QString("まど"));
        QCOMPARE(runs.at(1).toMap().value("text").toString(), QString("の"));
        QCOMPARE(runs.at(1).toMap().value("reading").toString(), QString());
        QCOMPARE(runs.at(2).toMap().value("reading").toString(), QString("そと"));
        QCOMPARE(runs.at(3).toMap().value("text").toString(), QString("は"));
    }

    void runsKeepUnclosedBraces()
    {
        const auto runs = Lyrics::runs("a{b");
        QCOMPARE(runs.size(), 1);
        QCOMPARE(runs.at(0).toMap().value("text").toString(), QString("a{b"));
    }

    void voiceSpeaksWithoutTheReadingMarks()
    {
        QCOMPARE(Voice::spokenText("{二人|ふたり}が{乗|の}っています"),
                 QString("二人が乗っています"));
        QCOMPARE(Voice::spokenText("plain line"), QString("plain line"));
        QCOMPARE(Voice::spokenText("a{b"), QString("a{b"));
        QCOMPARE(Voice::cacheKey("same").size(), 40);
        QVERIFY(Voice::cacheKey("one") != Voice::cacheKey("two"));
    }

    void voiceWithoutAnEngineSaysSo()
    {
        QTemporaryDir root;
        const QByteArray old = qgetenv("UTA_VOICE_ROOT");
        qputenv("UTA_VOICE_ROOT", root.path().toUtf8());
        Voice voice;
        QVERIFY(!voice.available());
        QSignalSpy failed(&voice, &Voice::failed);
        voice.speak("{歌|うた}");
        QCOMPARE(failed.count(), 1);
        QVERIFY(!failed.at(0).at(0).toString().isEmpty());
        if (old.isEmpty())
            qunsetenv("UTA_VOICE_ROOT");
        else
            qputenv("UTA_VOICE_ROOT", old);
    }

    void annotationsRoundTrip()
    {
        QTemporaryDir dir;
        Annotations annotations(dir.path());
        QVERIFY(annotations.forSong(dir.path() + "/song.lrc").isEmpty());

        QVERIFY(annotations.save(dir.path() + "/song.lrc", 2, "{歌|うた}", "一首歌"));
        const auto saved = annotations.forSong(dir.path() + "/song.lrc");
        QCOMPARE(saved.value("2").toMap().value("text").toString(), QString("{歌|うた}"));
        QCOMPARE(saved.value("2").toMap().value("gloss").toString(), QString("一首歌"));

        QVERIFY(annotations.save(dir.path() + "/song.lrc", 2, "", ""));
        QVERIFY(annotations.forSong(dir.path() + "/song.lrc").isEmpty());
    }

    void backendReadsTheFolderAndPairsAudio()
    {
        QTemporaryDir library, state;
        write(library.path() + "/a.lrc", "[ti:あ]\n[ar:x]\n[00:00.00]{歌|うた}\n");
        write(library.path() + "/a.mp3", "");
        write(library.path() + "/b.lrc", "[ti:い]\n[00:00.00]ふつう\n");

        Backend backend(library.path(), state.path());
        // The songs it ships come first; the folder follows.
        const int base = int(Songs::all().size());
        QCOMPARE(backend.tracks().size(), base + 2);
        // Sorted by title: あ before い.
        backend.loadSong(base);
        QCOMPARE(backend.title(), QString("あ"));
        QVERIFY(backend.hasAudio());
        QCOMPARE(backend.currentLine(), 0);

        backend.loadSong(base + 1);
        QCOMPARE(backend.title(), QString("い"));
        QVERIFY(!backend.hasAudio());
        QVERIFY(!backend.lines().isEmpty());
    }

    void songsShipWithTheirOwnWordsAndReadings()
    {
        const auto songs = Songs::all();
        QCOMPARE(int(songs.size()), 3);
        for (const auto &song : songs) {
            const auto built = Songs::load(song.id);
            QCOMPARE(built.id, song.id);
            QVERIFY(!built.texts.isEmpty());
            QCOMPARE(built.texts.size(), built.glosses.size());
            for (const auto &gloss : built.glosses)
                QVERIFY(!gloss.trimmed().isEmpty());
        }
    }

    void backendStartsWithTheSongsItShips()
    {
        QTemporaryDir library, state;
        Backend backend(library.path(), state.path());
        QCOMPARE(backend.tracks().size(), int(Songs::all().size()));
        QVERIFY(!backend.hasAudio());
        QVERIFY(!backend.lines().isEmpty());
        // A reading and a meaning come with the song, ready to read along.
        const auto runs = backend.lines().at(0).toMap().value("runs").toList();
        QVERIFY(runs.size() > 1);
        QCOMPARE(runs.at(0).toMap().value("reading").toString(), QString("まど"));
        QVERIFY(!backend.lines().at(0).toMap().value("gloss").toString().isEmpty());

        // Nothing is rendered or cached: the app makes no sound of its own.
        QVERIFY(!QFileInfo(state.path() + "/audio").exists());
    }

    void backendSavesAReadingWithoutTouchingTheLyrics()
    {
        QTemporaryDir library, state;
        const QString lyrics = library.path() + "/c.lrc";
        write(lyrics, "[ti:う]\n[00:00.00]{歌}\n");
        const QByteArray before = read(lyrics);

        Backend backend(library.path(), state.path());
        backend.loadSong(int(Songs::all().size()));
        QCOMPARE(backend.lineText(0), QString("{歌}"));

        backend.commitLine(0, "{歌|うた}", "歌");
        QCOMPARE(backend.lineText(0), QString("{歌|うた}"));
        QCOMPARE(backend.lineGloss(0), QString("歌"));
        const auto runs = backend.lines().at(0).toMap().value("runs").toList();
        QCOMPARE(runs.at(0).toMap().value("reading").toString(), QString("うた"));
        QCOMPARE(read(lyrics), before);
    }

    void backendStepsThroughLinesWithoutAudio()
    {
        QTemporaryDir library, state;
        write(library.path() + "/d.lrc", "[ti:え]\n[00:00.00]a\n[00:10.00]b\n[00:20.00]c\n");
        Backend backend(library.path(), state.path());
        backend.loadSong(int(Songs::all().size()));
        QCOMPARE(backend.currentLine(), 0);
        backend.playPause();
        QCOMPARE(backend.currentLine(), 1);
        backend.stepLine(-5);
        QCOMPARE(backend.currentLine(), 0);
        backend.stepLine(9);
        QCOMPARE(backend.currentLine(), 2);
    }

    void readingsSitAboveTheKanjiOnly()
    {
        QCOMPARE(Annotator::toHiragana(QStringLiteral("コトバ")), QStringLiteral("ことば"));
        const QString chasen =
            "言葉\tコトバ\t言葉\t名詞-一般\t\n"
            "の\tノ\tの\t助詞-連体化\t\n"
            "食べ\tタベ\t食べる\t動詞-自立\t一段\n"
            "EOS\n";
        QCOMPARE(Annotator::rubyFromChasen(chasen),
                 QStringLiteral("{言葉|ことば}の{食|た}べ"));
    }

    void localEngineReadsALine()
    {
        Annotator annotator;
        if (!annotator.available())
            QSKIP("no MeCab engine on this machine");
        QCOMPARE(annotator.annotate(QStringLiteral("言葉の意味")),
                 QStringLiteral("{言葉|ことば}の{意味|いみ}"));
    }

    void shareTextKeepsOnlyTheLink()
    {
        QCOMPARE(Backend::urlInText(QStringLiteral("分享单曲 | 夜の歌 http://163cn.tv/abc123 （来自网易云音乐）")),
                 QStringLiteral("http://163cn.tv/abc123"));
        QCOMPARE(Backend::urlInText(QStringLiteral("no address here")), QString());
        QCOMPARE(Backend::urlInText(QStringLiteral("look: https://example.com/a.mp3.")),
                 QStringLiteral("https://example.com/a.mp3"));

        QVERIFY(Backend::isMusicPage(QUrl("https://music.163.com/song?id=1")));
        QVERIFY(Backend::isMusicPage(QUrl("https://youtu.be/xyz")));
        QVERIFY(!Backend::isMusicPage(QUrl("https://example.com/song.mp3")));
    }

    void linksPairWithTheirSiblingLyrics()
    {
        const QUrl media("https://example.com/music/night%20song.mp3?token=1");
        const QUrl lrc = Backend::lyricsUrlFor(media);
        QCOMPARE(lrc.path(), QString("/music/night song.lrc"));
        QVERIFY(!lrc.hasQuery());
        QCOMPARE(Backend::lyricsUrlFor(QUrl("https://example.com/a/lrc.mp3")).toString(),
                 QString("https://example.com/a/lrc.lrc"));
        QVERIFY(Backend::isLyricsUrl(QUrl("https://example.com/x.LRC")));
        QVERIFY(Backend::isLyricsUrl(QUrl("https://example.com/x.lrc?raw=1")));
        QVERIFY(!Backend::isLyricsUrl(QUrl("https://example.com/x.mp3")));
        QVERIFY(!Backend::lyricsUrlFor(QUrl("https://example.com/")).isValid());
    }

    void linksOpenAsSongs()
    {
        QTemporaryDir library, state;
        Backend backend(library.path(), state.path());
        QVERIFY(!backend.openUrl("not a link"));
        QVERIFY(!backend.notice().isEmpty());
        QVERIFY(!backend.openUrl("ftp://example.com/a.mp3"));

        // A closed port: the lyric fetch fails at once, but the song still opens.
        QVERIFY(backend.openUrl("http://127.0.0.1:9/song.mp3"));
        const auto tracks = backend.tracks();
        QCOMPARE(int(tracks.size()), int(Songs::all().size()) + 1);
        const auto last = tracks.last().toMap();
        QCOMPARE(last.value("title").toString(), QString("song"));
        QVERIFY(last.value("hasAudio").toBool());
        QCOMPARE(backend.title(), QString("song"));
    }

    void themeKeepsCornersSharpWithoutHyprland()
    {
        // A hyprctl that cannot run leaves the corners sharp, like Omarchy's
        // default; the palette starts light here so the test is the same
        // anywhere.
        QTemporaryDir dir;
        QSettings prefs(dir.filePath("prefs.ini"), QSettings::IniFormat);
        prefs.setValue("appearance/dark", false);
        prefs.sync();

        Theme theme(nullptr, QStringLiteral("/nonexistent/hyprctl"), prefs.fileName());
        QCOMPARE(theme.accent(), QString("#D97757"));
        QCOMPARE(theme.radius(), 0);
    }

    void themeTurnsDarkAndRemembersIt()
    {
        QTemporaryDir dir;
        const QString prefs = dir.filePath("prefs.ini");
        {
            QSettings start(prefs, QSettings::IniFormat);
            start.setValue("appearance/dark", false);
            start.sync();
        }
        {
            Theme theme(nullptr, QStringLiteral("/nonexistent/hyprctl"), prefs);
            QCOMPARE(theme.canvas(), QString("#FAF9F5"));
            theme.setDark(true);
            QCOMPARE(theme.canvas(), QString("#262624"));
            QCOMPARE(theme.ink(), QString("#F0EEE6"));
        }
        Theme again(nullptr, QStringLiteral("/nonexistent/hyprctl"), prefs);
        QVERIFY(again.dark());
        QCOMPARE(again.rail(), QString("#1F1E1D"));
        again.setDark(false);
        QCOMPARE(again.canvas(), QString("#FAF9F5"));
    }

    void themeFollowsHyprlandRounding()
    {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json"), command = dir.filePath("hyprctl");
        auto script = [](const QString &path, const QByteArray &data) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        QVERIFY(script(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n"));
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(script(response, "{\"int\":0}"));

        QSettings prefs(dir.filePath("prefs.ini"), QSettings::IniFormat);
        prefs.setValue("appearance/dark", false);
        prefs.sync();
        Theme theme(nullptr, command, prefs.fileName());
        QCOMPARE(theme.radius(), 0);
        QVERIFY(script(response, "{\"int\":8}"));
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Play").isNull());
    }

    void translatorFollowsOmarchyLanguage()
    {
        QTemporaryDir dir;
        write(dir.path() + "/language", "zh-CN\n");
        write(dir.path() + "/zh.json", R"({"Play": "播放"})");
        write(dir.path() + "/zh-CN.json", R"({"Pause": "暂停"})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("zh-CN"));
        QCOMPARE(translator.translate("Main", "Pause"), QString("暂停"));
        QCOMPARE(translator.translate("Main", "Play"), QString("播放"));
        QVERIFY(translator.translate("Main", "Keys").isNull());
    }

    void sttPutsLinesWhereItHeardThem()
    {
        const QList<LyricLine> lines{{0, "二人が乗っています"}, {0, "果てしない夢を抱いて"}};
        QVariantList segments;
        segments << segment("二人が乗っています", 1000, 5000)
                 << segment("果てしない夢を抱いて", 6000, 9000);

        const auto times = Stt::alignTimes(lines, segments);
        QCOMPARE(times.size(), 2);
        QCOMPARE(times.at(0), qint64(1000));
        QCOMPARE(times.at(1), qint64(6000));
    }

    void sttIgnoresCreditsBeforeTheSong()
    {
        const QList<LyricLine> lines{{0, "二人が乗っています"}};
        QVariantList segments;
        segments << segment("作詞・作曲・編曲 初音ミク", 0, 29000)
                 << segment("二人が乗っています", 30000, 34000);

        const auto times = Stt::alignTimes(lines, segments);
        QCOMPARE(times.at(0), qint64(30000));
    }

    void sttFoldsKanaAndDropsPunctuation()
    {
        QCOMPARE(Stt::normalized("カタカナ、漢字。"), QString("かたかな漢字"));
        QCOMPARE(Stt::normalized("「願い」〜"), QString("願い"));
    }

    void alignmentsKeepTimingsApartFromTheLyrics()
    {
        QTemporaryDir dir;
        Alignments store(dir.path());
        QVERIFY(store.save("song.lrc", {1000, 5000, 9000}));

        const auto times = store.forSong("song.lrc", 3);
        QCOMPARE(times, QVector<qint64>({1000, 5000, 9000}));
        QVERIFY(store.forSong("song.lrc", 4).isEmpty());
        QVERIFY(store.forSong("other.lrc", 3).isEmpty());
    }

private:
    static QVariantMap token(const QString &text, qint64 from, qint64 to)
    {
        return QVariantMap{{"text", text},
                           {"offsets", QVariantMap{{"from", double(from)}, {"to", double(to)}}}};
    }

    static QVariantMap segment(const QString &text, qint64 from, qint64 to)
    {
        return QVariantMap{{"text", text},
                           {"tokens", QVariantList{token(text, from, to)}}};
    }

    static void write(const QString &path, const QByteArray &contents)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }

    static QByteArray read(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return file.readAll();
    }
};

QTEST_MAIN(UtaTests)
#include "uta_tests.moc"
