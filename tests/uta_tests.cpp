#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include "annotations.h"
#include "backend.h"
#include "lyrics.h"
#include "song.h"
#include "theme.h"
#include "translator.h"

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
        QCOMPARE(Songs::morae("{窓|まど}の{外|そと}は"), 6);
        QCOMPARE(Songs::morae("ただ 歌おう"), 5);
    }

    void synthKeepsTheLyricsAndTheAudioOnOneClock()
    {
        const auto built = Songs::load("hajimete");
        const auto schedule = Synth::schedule(built);
        QCOMPARE(int(schedule.size()), built.texts.size());
        QVERIFY(schedule.total > 0);
        for (int i = 1; i < int(schedule.size()); ++i) {
            QVERIFY(schedule.starts.at(i) > schedule.starts.at(i - 1));
            QVERIFY(schedule.lengths.at(i - 1) > 0);
        }
        // Every line has room to be sung before the next one starts.
        for (int i = 0; i < int(schedule.size()) - 1; ++i)
            QVERIFY(schedule.starts.at(i) + schedule.lengths.at(i) <= schedule.starts.at(i + 1));

        const auto times = Synth::millisecondTimes(schedule);
        QCOMPARE(int(times.size()), built.texts.size());
        QVERIFY(times.at(0) > 0);
        QVERIFY(times.at(times.size() - 1) * 44100 / 1000 < schedule.total);
    }

    void synthWritesAPlayableWavOnce()
    {
        QTemporaryDir dir;
        const auto built = Songs::load("amenoato");
        const auto schedule = Synth::schedule(built);
        const QString wav = Synth::ensureWav(built, dir.path() + "/audio");
        QVERIFY(!wav.isEmpty());
        QVERIFY(QFileInfo::exists(wav));

        QFile file(wav);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray head = file.read(44);
        QCOMPARE(head.size(), 44);
        QCOMPARE(head.left(4), QByteArray("RIFF"));
        QCOMPARE(head.mid(8, 4), QByteArray("WAVE"));
        QCOMPARE(head.mid(36, 4), QByteArray("data"));
        QCOMPARE(head.mid(20, 2), QByteArray::fromHex("0100"));  // PCM
        QCOMPARE(head.mid(22, 2), QByteArray::fromHex("0100"));  // mono
        QCOMPARE(head.mid(24, 4), QByteArray::fromHex("44ac0000"));  // 44100
        QCOMPARE(head.mid(34, 2), QByteArray::fromHex("1000"));  // 16-bit
        QCOMPARE(file.size(), 44 + schedule.total * 2);
    }

    void backendStartsWithTheSongsItShips()
    {
        QTemporaryDir library, state;
        Backend backend(library.path(), state.path());
        QCOMPARE(backend.tracks().size(), int(Songs::all().size()));
        QVERIFY(backend.hasAudio());
        QVERIFY(!backend.lines().isEmpty());
        // A reading and a meaning come with the song, ready to read along.
        const auto runs = backend.lines().at(0).toMap().value("runs").toList();
        QVERIFY(runs.size() > 1);
        QCOMPARE(runs.at(0).toMap().value("reading").toString(), QString("まど"));
        QVERIFY(!backend.lines().at(0).toMap().value("gloss").toString().isEmpty());

        const QString wav = state.path() + "/audio/hajimete-v2.wav";
        QVERIFY(QFileInfo::exists(wav));
        QVERIFY(QFileInfo(wav).size() > 44);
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
        // default; no desktop is consulted, so the test is the same anywhere.
        Theme theme(nullptr, QStringLiteral("/nonexistent/hyprctl"));
        QCOMPARE(theme.accent(), QString("#D97757"));
        QCOMPARE(theme.radius(), 0);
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

        Theme theme(nullptr, command);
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

private:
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
