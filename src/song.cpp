#include "song.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QVector>
#include <cmath>

namespace {

const QStringList kSongIds{"hajimete", "yoruno", "amenoato"};

// The scale the melody walks: A minor pentatonic (A C D E G), one octave up.
const int kScale[] = {57, 60, 62, 64, 67, 69, 72};

// How the melody moves through a line, in degrees of that scale. It repeats
// with a shift per line, so no two lines are identical but the song stays
// familiar.
const int kContour[] = {0, 1, 3, 2, 4, 2, 3, 0};

double frequency(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }

double envelope(double t, double duration) {
    // Plucked at the start, dying away over the note: the sound of a music box.
    const double rise = 1.0 - std::exp(-t / 0.012);
    return rise * std::exp(-2.2 * t / duration);
}

} // namespace

int Songs::morae(const QString &text) {
    int count = 0;
    for (int i = 0; i < text.size(); ++i) {
        if (text.at(i) == '{') {
            const int close = text.indexOf('}', i);
            if (close > i) {
                const QString inside = text.mid(i + 1, close - i - 1);
                const QString base = inside.section('|', 0, 0).trimmed();
                const QString reading = inside.section('|', 1, 1).trimmed();
                count += reading.isEmpty() ? base.size() : reading.size();
                i = close;
                continue;
            }
        }
        if (!text.at(i).isSpace())
            ++count;
    }
    return count;
}

BuiltinSong Songs::load(const QString &id) {
    BuiltinSong song;
    song.id = id;

    QFile file(":/songs/" + id + ".json");
    if (!file.open(QIODevice::ReadOnly))
        return song;
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    song.title = object.value("title").toString();
    song.artist = object.value("artist").toString();
    for (const auto &line : object.value("lines").toArray()) {
        const QJsonObject entry = line.toObject();
        song.texts.append(entry.value("text").toString());
        song.glosses.append(entry.value("gloss").toString());
    }
    return song;
}

QList<BuiltinSong> Songs::all() {
    QList<BuiltinSong> songs;
    for (const auto &id : kSongIds) {
        const auto song = load(id);
        if (!song.texts.isEmpty())
            songs.append(song);
    }
    return songs;
}

namespace Synth {

Schedule schedule(const BuiltinSong &song, int sampleRate) {
    Schedule result;
    result.intro = qint64(song.introSeconds * sampleRate);
    qint64 cursor = result.intro;
    for (const auto &text : song.texts) {
        // A line lasts as long as it takes to sing its morae, with a floor so
        // short lines are not rushed.
        const int count = qMax(1, Songs::morae(text));
        const double seconds = qMax(2.4, count * song.secondsPerMora);
        const qint64 length = qint64(seconds * sampleRate);
        result.starts.append(cursor);
        result.lengths.append(length);
        cursor += length;
    }
    result.total = cursor + qint64(song.outroSeconds * sampleRate);
    return result;
}

QList<qint64> millisecondTimes(const Schedule &schedule, int sampleRate) {
    QList<qint64> times;
    for (const auto start : schedule.starts)
        times.append(start * 1000 / sampleRate);
    return times;
}

QByteArray render(const BuiltinSong &song, const Schedule &schedule, int sampleRate) {
    const int samples = int(schedule.total);
    QVector<float> mix(samples, 0.0f);

    auto add = [&mix, samples](int index, double value) {
        if (index >= 0 && index < samples)
            mix[index] += float(value);
    };

    // A chord under every line, changing line by line: A, D, A, C.
    const int kChordRoots[] = {57, 62, 57, 60};
    for (int line = 0; line < schedule.starts.size(); ++line) {
        const qint64 start = schedule.starts.at(line);
        const qint64 length = schedule.lengths.at(line);
        const int root = kChordRoots[line % 4];
        for (qint64 i = 0; i < length; ++i) {
            const double t = double(i) / sampleRate;
            const double duration = double(length) / sampleRate;
            // Ease in and out so chords do not click at the joins.
            const double shape = std::min(1.0, t / 0.45) * std::min(1.0, (duration - t) / 0.35);
            double chord = 0.0;
            for (const int interval : {0, 7, 12})
                chord += std::sin(2.0 * M_PI * frequency(root + interval) * t);
            add(int(start + i), chord * 0.045 * shape);

            const double bass = std::sin(2.0 * M_PI * frequency(root - 12) * t);
            add(int(start + i), bass * 0.05 * shape);
        }
    }

    // Intro: a single soft chord, so the track does not start mid-air.
    for (qint64 i = 0; i < schedule.intro; ++i) {
        const double t = double(i) / sampleRate;
        const double shape = std::min(1.0, t / 0.6);
        double chord = 0.0;
        for (const int interval : {0, 7, 12})
            chord += std::sin(2.0 * M_PI * frequency(57 + interval) * t);
        add(int(i), chord * 0.03 * shape);
    }

    // One note per mora, so the melody follows the words being read.
    for (int line = 0; line < schedule.starts.size(); ++line) {
        const int count = qMax(1, Songs::morae(song.texts.at(line)));
        const qint64 start = schedule.starts.at(line);
        const qint64 length = schedule.lengths.at(line);
        const double noteSeconds = double(length) / sampleRate / count;
        for (int mora = 0; mora < count; ++mora) {
            const int degree = mora == count - 1 ? 0 : kContour[(mora + line * 2) % 8];
            const double f = frequency(kScale[degree]);
            const qint64 noteStart = start + qint64(mora * noteSeconds * sampleRate);
            const qint64 noteSamples = qint64(noteSeconds * sampleRate);
            for (qint64 i = 0; i < noteSamples; ++i) {
                const double t = double(i) / sampleRate;
                const double vibrato = 1.0 + 0.004 * std::sin(2.0 * M_PI * 5.5 * t);
                const double tone = std::sin(2.0 * M_PI * f * vibrato * t)
                                    + 0.22 * std::sin(2.0 * M_PI * f * 2.0 * vibrato * t);
                add(int(noteStart + i), tone * 0.52 * envelope(t, noteSeconds));
            }
        }
    }

    // Outro: the last chord held and faded.
    const qint64 outroStart = schedule.total - qint64(song.outroSeconds * sampleRate);
    for (qint64 i = 0; i < qint64(song.outroSeconds * sampleRate); ++i) {
        const double t = double(i) / sampleRate;
        const double duration = song.outroSeconds;
        const double shape = std::min(1.0, (duration - t) / duration);
        double chord = 0.0;
        for (const int interval : {0, 7, 12})
            chord += std::sin(2.0 * M_PI * frequency(57 + interval) * t);
        add(int(outroStart + i), chord * 0.03 * shape);
    }

    QByteArray wav;
    wav.reserve(44 + samples * 2);
    const quint32 dataSize = quint32(samples * 2);
    const quint32 riffSize = 36 + dataSize;

    auto put = [&wav](const char *text, int size) { wav.append(text, size); };
    auto put32 = [&wav](quint32 value) {
        wav.append(char(value & 0xff));
        wav.append(char((value >> 8) & 0xff));
        wav.append(char((value >> 16) & 0xff));
        wav.append(char((value >> 24) & 0xff));
    };
    auto put16 = [&wav](quint16 value) {
        wav.append(char(value & 0xff));
        wav.append(char((value >> 8) & 0xff));
    };

    put("RIFF", 4);
    put32(riffSize);
    put("WAVE", 4);
    put("fmt ", 4);
    put32(16);
    put16(1);              // PCM
    put16(1);              // mono
    put32(quint32(sampleRate));
    put32(quint32(sampleRate * 2));
    put16(2);
    put16(16);
    put("data", 4);
    put32(dataSize);

    for (const float value : mix) {
        const double clamped = std::clamp(double(value), -1.0, 1.0);
        put16(quint16(qint16(clamped * 32000))); // qint16 conversion truncates toward zero
    }
    return wav;
}

QString ensureWav(const BuiltinSong &song, const QString &directory) {
    const QString path = directory + "/" + song.id + "-v2.wav";
    if (QFileInfo(path).size() > 44)
        return path;

    QDir().mkpath(directory);
    const QByteArray wav = render(song, schedule(song));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    if (file.write(wav) != wav.size() || !file.commit())
        return {};
    return path;
}

} // namespace Synth
