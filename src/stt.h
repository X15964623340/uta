#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

#include "lyrics.h"

class QProcess;

// Japanese speech, written down locally. A whisper.cpp build and one model
// live under ~/.local/share/uta/stt; the app drives them as a background
// process and keeps the tokens' own timestamps.
//
// Two jobs: a whole song, so its known lines can be put back on the timeline,
// and a few seconds from the microphone, so a read-along can be scored.
class Stt : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)

public:
    explicit Stt(QObject *parent = nullptr);

    bool available() const;
    bool busy() const { return m_busy; }
    int progress() const { return m_progress; }

    // Transcribes a whole local song, then matches its tokens against the
    // lyrics the app already shows. Nothing is written here.
    void transcribeSong(const QString &audioPath, qint64 duration,
                        const QList<LyricLine> &lyrics, const QString &identity);

    // A short recording of the user reading one line. Returns the words and a
    // rough score.
    void transcribeClip(const QString &audioPath, qint64 duration,
                        const QString &expected, int line);

    // The alignment itself, apart from the process: a monotonic match of the
    // lyric characters to the tokens, with a time for every line. Public so
    // the tests can feed it a transcript without a model.
    static QVector<qint64> alignTimes(const QList<LyricLine> &lines, const QVariantList &segments);

    // Katakana to hiragana, full-width to the same, and punctuation away.
    static QString normalized(const QString &text);

    signals:
    void aligned(const QString &identity, const QVariantList &times, const QString &transcript);
    void heard(const QString &text, int score, int line);
    void failed(const QString &message);
    void busyChanged();
    void progressChanged();

private:
    enum class Mode { Idle, Song, Clip };

    void start(const QString &audioPath, qint64 duration, bool song);
    void startWhisper();
    void finished(int code, int status);
    void readTranscript();
    void fail(const QString &message);
    void setBusy(bool busy);
    void setProgress(int progress);

    QString root() const;
    QString modelPath() const;
    QString clipModelPath() const;
    QString binaryPath() const;
    QString cacheKey(const QString &audioPath) const;
    QString cacheDirectory() const;
    bool isHallucination(const QString &text) const;
    int scoreAgainst(const QString &heard, const QString &expected) const;

    static QString temporaryBase();

    Mode m_mode = Mode::Idle;
    bool m_converting = false;
    bool m_busy = false;
    int m_progress = 0;
    qint64 m_duration = 0;
    QString m_audio;
    QString m_wav;
    QString m_base;
    QString m_stderr;
    QString m_identity;
    QString m_expected;
    int m_line = -1;
    QList<LyricLine> m_lyrics;
    QProcess *m_process = nullptr;
};
