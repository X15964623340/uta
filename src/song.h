#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// A song that ships with the app: lyrics, meanings, and no audio file at all.
// The backing track is rendered from code (see Synth) so the app is whole on
// its own, with no downloads and nothing to put in ~/Music.
struct BuiltinSong {
    QString id;
    QString title;
    QString artist;
    QStringList texts;
    QStringList glosses;

    // How long one mora takes to sing, and how long the track waits before the
    // first line. Both feed the scheduler, so the lyrics and the audio can
    // never drift apart.
    double secondsPerMora = 0.34;
    double introSeconds = 1.1;
    double outroSeconds = 1.2;
};

namespace Songs {

// Every song compiled into the binary, in the order the rail lists them.
QList<BuiltinSong> all();

// One song by its id; empty lyrics when the id is unknown.
BuiltinSong load(const QString &id);

// Kana in a lyric line, readings included: {窓|まど}の{外|そと}は is six.
int morae(const QString &text);

}

namespace Synth {

// Where a line starts and how long it lasts, counted in samples of the audio
// that will be rendered. Lyrics and audio read the same schedule.
struct Schedule {
    qint64 intro = 0;
    QList<qint64> starts;
    QList<qint64> lengths;
    qint64 total = 0;

    int size() const { return int(starts.size()); }
};

Schedule schedule(const BuiltinSong &song, int sampleRate = 44100);

// Line start times in milliseconds, ready for the lyrics.
QList<qint64> millisecondTimes(const Schedule &schedule, int sampleRate = 44100);

// A complete 16-bit mono WAV: a music-box melody that gives each mora a note,
// a soft chord under each line, and a low bass. Gentle on purpose — it is a
// backing track to read along to, not a performance.
QByteArray render(const BuiltinSong &song, const Schedule &schedule, int sampleRate = 44100);

// Renders once into the cache and returns the path, or an empty string when
// the cache cannot be written.
QString ensureWav(const BuiltinSong &song, const QString &directory);

}
