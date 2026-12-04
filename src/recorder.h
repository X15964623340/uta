#pragma once

#include <QAudioFormat>
#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QString>

class QAudioSource;
class QIODevice;

// A short recording from the default microphone, so a line can be read back
// and heard by the same speech model that listens to the songs. The platform
// decides the sample rate; ffmpeg brings it down to 16 kHz for the model.
class Recorder : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)

public:
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder() override;

    bool recording() const { return m_recording; }

public slots:
    void start();
    void stop();
    void cancel();

signals:
    void recordingChanged();
    void recorded(const QString &path, qint64 duration);
    void failed(const QString &message);

private:
    void finish(bool keep);
    QString writeWave(const QByteArray &samples, const QAudioFormat &format) const;

    QAudioSource *m_source = nullptr;
    QIODevice *m_io = nullptr;
    QByteArray m_samples;
    QAudioFormat m_format;
    QElapsedTimer m_clock;
    bool m_recording = false;
};
