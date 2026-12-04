#include "recorder.h"

#include <QAudioDevice>
#include <QAudioSource>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMediaDevices>
#include <QStandardPaths>
#include <QUuid>

namespace {

void put32(QByteArray &bytes, quint32 value) {
    bytes.append(char(value & 0xff));
    bytes.append(char((value >> 8) & 0xff));
    bytes.append(char((value >> 16) & 0xff));
    bytes.append(char((value >> 24) & 0xff));
}

void put16(QByteArray &bytes, quint16 value) {
    bytes.append(char(value & 0xff));
    bytes.append(char((value >> 8) & 0xff));
}

} // namespace

Recorder::Recorder(QObject *parent) : QObject(parent) {}

Recorder::~Recorder() {
    cancel();
}

void Recorder::start() {
    if (m_recording)
        return;

    const QAudioDevice device = QMediaDevices::defaultAudioInput();
    if (device.isNull()) {
        emit failed(tr("There is no microphone to record from."));
        return;
    }

    // 16 kHz would be ideal for the model, but many USB microphones only offer
    // 44.1 or 48 kHz. Take the device's own rate and let ffmpeg resample.
    QAudioFormat format = device.preferredFormat();
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format)) {
        format.setChannelCount(device.preferredFormat().channelCount());
        if (!device.isFormatSupported(format)) {
            emit failed(tr("This microphone does not offer 16-bit audio."));
            return;
        }
    }

    m_format = format;
    m_samples.clear();
    m_source = new QAudioSource(device, format, this);
    m_io = m_source->start();
    if (!m_io || m_source->error() != QAudio::NoError) {
        const QString message = m_source->error() == QAudio::OpenError
                                    ? tr("The microphone is busy.")
                                    : tr("The microphone did not start.");
        cancel();
        emit failed(message);
        return;
    }

    connect(m_io, &QIODevice::readyRead, this, [this] {
        if (m_io)
            m_samples.append(m_io->readAll());
    });

    m_clock.start();
    m_recording = true;
    emit recordingChanged();
}

void Recorder::stop() {
    if (!m_recording)
        return;
    finish(true);
}

void Recorder::cancel() {
    if (m_source) {
        m_source->stop();
        m_source->deleteLater();
        m_source = nullptr;
    }
    m_io = nullptr;
    if (m_recording) {
        m_recording = false;
        emit recordingChanged();
    }
}

void Recorder::finish(bool keep) {
    if (m_source) {
        // Pull whatever the backend still holds before stopping it.
        if (m_io)
            m_samples.append(m_io->readAll());
        m_source->stop();
        m_source->deleteLater();
        m_source = nullptr;
    }
    m_io = nullptr;

    const qint64 duration = m_clock.isValid() ? m_clock.elapsed() : 0;
    m_clock.invalidate();
    m_recording = false;
    emit recordingChanged();

    if (!keep || m_samples.isEmpty()) {
        emit failed(tr("The microphone heard nothing."));
        return;
    }

    const QString path = writeWave(m_samples, m_format);
    if (path.isEmpty()) {
        emit failed(tr("The recording could not be saved."));
        return;
    }
    emit recorded(path, duration);
}

QString Recorder::writeWave(const QByteArray &samples, const QAudioFormat &format) const {
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/stt";
    QDir().mkpath(directory);
    const QString path = directory + "/mic-"
                         + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".wav";

    const quint16 channels = quint16(format.channelCount());
    const quint32 rate = quint32(format.sampleRate());
    const quint16 bits = 16;
    const quint32 bytesPerSecond = rate * channels * bits / 8;

    QByteArray wave;
    wave.reserve(44 + samples.size());
    wave.append("RIFF");
    put32(wave, quint32(36 + samples.size()));
    wave.append("WAVEfmt ");
    put32(wave, 16);
    put16(wave, 1);
    put16(wave, channels);
    put32(wave, rate);
    put32(wave, bytesPerSecond);
    put16(wave, quint16(channels * bits / 8));
    put16(wave, bits);
    wave.append("data");
    put32(wave, quint32(samples.size()));
    wave.append(samples);

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(wave);
    file.close();
    return path;
}
