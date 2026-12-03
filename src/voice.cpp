#include "voice.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

namespace {

QString cacheRoot() {
    QString root = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (root.isEmpty())
        root = QDir::homePath() + "/.cache";
    return root + "/uta/voice";
}

QString lastLine(const QString &log) {
    const QStringList lines = log.split('\n', Qt::SkipEmptyParts);
    if (lines.isEmpty())
        return QString();
    QString last = lines.last().trimmed();
    if (last.size() > 160)
        last = last.right(160);
    return last;
}

} // namespace

Voice::Voice(QObject *parent) : QObject(parent) {
    m_root = qEnvironmentVariable("UTA_VOICE_ROOT");
    if (m_root.isEmpty())
        m_root = QDir::homePath() + "/.local/share/uta/voice";
    m_piper = m_root + "/venv/bin/piper";
    m_model = m_root + "/model/ja_JP-hi_fi_captain-medium.onnx";

    m_output.setVolume(1.0);
    m_player.setAudioOutput(&m_output);

    connect(&m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status != QMediaPlayer::EndOfMedia || !m_speaking)
            return;
        m_speaking = false;
        emit speakingChanged();
        emit finished();
    });
    connect(&m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, const QString &message) {
        if (!m_speaking || error == QMediaPlayer::NoError)
            return;
        m_speaking = false;
        emit speakingChanged();
        fail(tr("The voice did not play: %1").arg(message));
    });
}

Voice::~Voice() {
    stop();
}

bool Voice::available() const {
    return QFileInfo(m_piper).isExecutable() && QFileInfo(m_model).isFile()
           && QFileInfo(m_model + ".json").isFile();
}

QString Voice::spokenText(const QString &line) {
    QString out;
    out.reserve(line.size());
    for (int i = 0; i < line.size(); ++i) {
        if (line.at(i) != QLatin1Char('{')) {
            out += line.at(i);
            continue;
        }
        const int bar = line.indexOf(QLatin1Char('|'), i + 1);
        const int end = line.indexOf(QLatin1Char('}'), i + 1);
        if (bar < 0 || end < 0 || bar > end) {
            out += line.at(i);
            continue;
        }
        out += line.mid(i + 1, bar - i - 1);
        i = end;
    }
    return out;
}

QString Voice::cacheKey(const QString &text) {
    const QByteArray hash = QCryptographicHash::hash(("uta-voice-1|" + text).toUtf8(),
                                                     QCryptographicHash::Sha1).toHex();
    return QString::fromLatin1(hash);
}

QString Voice::cacheFile(const QString &text) const {
    return cacheRoot() + "/" + cacheKey(text) + ".wav";
}

void Voice::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void Voice::fail(const QString &message) {
    setBusy(false);
    if (m_speaking) {
        m_speaking = false;
        emit speakingChanged();
    }
    emit failed(message);
}

void Voice::play(const QString &path) {
    m_player.stop();
    m_player.setSource(QUrl::fromLocalFile(path));
    m_player.play();
    if (!m_speaking) {
        m_speaking = true;
        emit speakingChanged();
    }
}

void Voice::stop() {
    if (m_process) {
        QProcess *process = m_process;
        m_process = nullptr;
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(1000);
        }
        process->deleteLater();
    }
    if (!m_part.isEmpty()) {
        QFile::remove(m_part);
        m_part.clear();
    }
    m_player.stop();
    m_player.setSource(QUrl());
    setBusy(false);
    if (m_speaking) {
        m_speaking = false;
        emit speakingChanged();
    }
}

void Voice::speak(const QString &text) {
    stop();
    const QString plain = spokenText(text).trimmed();
    if (plain.isEmpty()) {
        fail(tr("There is nothing to read on this line."));
        return;
    }
    if (!available()) {
        fail(tr("The Japanese voice is not installed. Run uta-install-voice."));
        return;
    }

    const QString target = cacheFile(plain);
    if (QFileInfo(target).isFile() && QFileInfo(target).size() > 0) {
        play(target);
        return;
    }

    QDir().mkpath(QFileInfo(target).absolutePath());
    const QString part = target + ".part";
    m_part = part;
    QFile::remove(part);

    QProcess *process = new QProcess(this);
    m_process = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->setProgram(m_piper);
    process->setArguments({"-m", m_model, "-f", part, "-s", "0", "--length-scale", "1.0"});

    connect(process, &QProcess::finished, this,
            [this, process, part, target](int code, QProcess::ExitStatus status) {
                QString log = QString::fromUtf8(process->readAll()).trimmed();
                if (m_part == part)
                    m_part.clear();
                if (m_process == process)
                    m_process = nullptr;
                process->deleteLater();

                if (status == QProcess::NormalExit && code == 0
                    && QFileInfo(part).isFile() && QFileInfo(part).size() > 0) {
                    QFile::remove(target);
                    if (!QFile::rename(part, target)) {
                        QFile::remove(part);
                        fail(tr("The voice could not be written: %1")
                                 .arg(tr("the cache is not writable")));
                        return;
                    }
                    setBusy(false);
                    play(target);
                    return;
                }
                QFile::remove(part);
                setBusy(false);
                fail(tr("The voice could not be written: %1")
                         .arg(lastLine(log).isEmpty() ? tr("the engine stopped early") : lastLine(log)));
            });

    connect(process, &QProcess::errorOccurred, this,
            [this, process, part](QProcess::ProcessError error) {
                if (error != QProcess::FailedToStart || m_process != process)
                    return;
                m_process = nullptr;
                if (m_part == part)
                    m_part.clear();
                process->deleteLater();
                QFile::remove(part);
                fail(tr("The Japanese voice could not start. Run uta-install-voice."));
            });

    connect(process, &QProcess::started, this, [process, plain] {
        process->write(plain.toUtf8() + "\n");
        process->closeWriteChannel();
    });

    setBusy(true);
    process->start();
}
