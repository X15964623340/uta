#pragma once

#include <QAudioOutput>
#include <QMediaPlayer>
#include <QObject>

class QProcess;

// A small, local Japanese voice. The engine is a Piper model with two
// speakers, driven through its command-line tool so the app stays free of
// ONNX and Python at build time. Lines are cached as WAV files, which makes
// the second reading of a line instant and keeps the app usable offline.
class Voice : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool speaking READ speaking NOTIFY speakingChanged)

public:
    explicit Voice(QObject *parent = nullptr);
    ~Voice() override;

    bool available() const;
    bool busy() const { return m_busy; }
    bool speaking() const { return m_speaking; }

    // The words without the {kanji|reading} marks the lyrics carry.
    static QString spokenText(const QString &line);
    static QString cacheKey(const QString &text);

public slots:
    void speak(const QString &text);
    void stop();

signals:
    void busyChanged();
    void speakingChanged();
    void finished();
    void failed(const QString &message);

private:
    void play(const QString &path);
    void fail(const QString &message);
    void setBusy(bool busy);
    QString cacheFile(const QString &text) const;

    QString m_root;
    QString m_piper;
    QString m_model;
    QString m_part;
    QProcess *m_process = nullptr;
    QMediaPlayer m_player;
    QAudioOutput m_output;
    bool m_busy = false;
    bool m_speaking = false;
};
