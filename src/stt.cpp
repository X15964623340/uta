#include "stt.h"

#include <QCryptographicHash>
#include <algorithm>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>

#include "voice.h"

Stt::Stt(QObject *parent) : QObject(parent) {}

QString Stt::root() const {
    const QString override = qEnvironmentVariable("UTA_WHISPER_ROOT");
    if (!override.isEmpty())
        return override;
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/uta/stt";
}

QString Stt::binaryPath() const { return root() + "/bin/whisper-cli"; }

QString Stt::modelPath() const { return root() + "/models/ggml-large-v3-turbo-q5_0.bin"; }

QString Stt::clipModelPath() const {
    // Whisper pads any clip to a 30-second window, and the large model spends
    // twenty seconds encoding that window. The base model is enough for one
    // line and brings the wait down to about a second.
    const QString base = root() + "/models/ggml-base.bin";
    return QFileInfo::exists(base) ? base : modelPath();
}

bool Stt::available() const {
    const QFileInfo binary(binaryPath());
    const QFileInfo model(modelPath());
    return binary.isFile() && binary.isExecutable() && model.isFile() && model.size() > 1024 * 1024;
}

QString Stt::cacheDirectory() const {
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/uta/stt";
}

QString Stt::cacheKey(const QString &audioPath) const {
    const QFileInfo audio(audioPath);
    const QFileInfo model(modelPath());
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(audio.absoluteFilePath().toUtf8());
    hash.addData(QByteArray::number(audio.size()));
    hash.addData(QByteArray::number(audio.lastModified().toMSecsSinceEpoch()));
    hash.addData(QByteArray::number(model.lastModified().toMSecsSinceEpoch()));
    return hash.result().toHex();
}

QString Stt::temporaryBase() {
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/uta/stt";
    QDir().mkpath(directory);
    return directory + "/clip-"
           + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool Stt::isHallucination(const QString &text) const {
    static const QStringList kWords{
        "作詞", "作曲", "編曲", "ご視聴", "チャンネル登録", "初音ミク", "字幕", "翻訳",
        "ご視聴ありがとう"};
    for (const auto &word : kWords)
        if (text.contains(word))
            return true;
    return false;
}

QString Stt::normalized(const QString &text) {
    QString folded = text.normalized(QString::NormalizationForm_KC);
    QString out;
    out.reserve(folded.size());
    for (QChar c : folded) {
        // Katakana and hiragana are the same sounds; the lyrics freely mix the
        // two, while the model writes mostly katakana. Folding one into the
        // other lets a missing dakuten still line up as a substitution.
        const int code = c.unicode();
        if (code >= 0x30A1 && code <= 0x30F6)
            c = QChar(code - 0x60);
        if (c.isLetterOrNumber())
            out.append(c);
    }
    return out;
}

QVector<qint64> Stt::alignTimes(const QList<LyricLine> &lines, const QVariantList &segments) {
    QVector<qint64> fallback;
    fallback.reserve(lines.size());
    for (const auto &line : lines)
        fallback.append(line.time);

    QVector<QString> rec;
    QVector<qint64> recAt;
    for (const auto &value : segments) {
        const QVariantMap segment = value.toMap();
        const QString text = segment.value("text").toString();
        if (text.trimmed().isEmpty() || text.contains("作詞") || text.contains("作曲")
            || text.contains("編曲") || text.contains("ご視聴") || text.contains("チャンネル登録"))
            continue;

        const QVariantList tokens = segment.value("tokens").toList();
        for (const auto &entry : tokens) {
            const QVariantMap token = entry.toMap();
            const QString raw = token.value("text").toString();
            if (raw.startsWith("[_"))
                continue;
            const QString piece = normalized(raw);
            if (piece.isEmpty())
                continue;

            const QVariantMap offsets = token.value("offsets").toMap();
            qint64 from = offsets.value("from").toLongLong();
            qint64 to = offsets.value("to").toLongLong();
            if (to <= from)
                to = from + 1;
            const int count = piece.size();
            for (int k = 0; k < count; ++k) {
                rec.append(piece.at(k));
                // A token can be a word; spreading its span over the characters
                // keeps the first syllable from claiming the whole word.
                recAt.append(from + (to - from) * k / count);
            }
        }
    }

    QVector<QString> lyric;
    QVector<int> lyricLine;
    for (int i = 0; i < lines.size(); ++i) {
        const QString plain = normalized(Voice::spokenText(lines.at(i).text));
        for (const QChar c : plain) {
            lyric.append(QString(c));
            lyricLine.append(i);
        }
    }

    if (rec.isEmpty() || lyric.isEmpty())
        return fallback;

    const int n = lyric.size();
    const int m = rec.size();
    const int kSub = 14;
    const int kDropLyric = 10;
    const int kDropRec = 8;
    QVector<int> dp((n + 1) * (m + 1));
    auto cell = [&](int i, int j) -> int & { return dp[i * (m + 1) + j]; };
    for (int i = 1; i <= n; ++i)
        cell(i, 0) = cell(i - 1, 0) + kDropLyric;
    for (int j = 1; j <= m; ++j)
        cell(0, j) = cell(0, j - 1) + kDropRec;
    for (int i = 1; i <= n; ++i) {
        for (int j = 1; j <= m; ++j) {
            const int same = lyric.at(i - 1) == rec.at(j - 1) ? 0 : kSub;
            cell(i, j) = std::min({cell(i - 1, j - 1) + same,
                                   cell(i - 1, j) + kDropLyric,
                                   cell(i, j - 1) + kDropRec});
        }
    }

    QVector<int> match(n, -1);
    int i = n;
    int j = m;
    while (i > 0 && j > 0) {
        const int same = lyric.at(i - 1) == rec.at(j - 1) ? 0 : kSub;
        if (cell(i, j) == cell(i - 1, j - 1) + same) {
            match[i - 1] = j - 1;
            --i;
            --j;
        } else if (cell(i, j) == cell(i - 1, j) + kDropLyric) {
            --i;
        } else {
            --j;
        }
    }

    QVector<qint64> times(lines.size(), -1);
    for (int k = 0; k < n; ++k) {
        if (match.at(k) < 0)
            continue;
        const int line = lyricLine.at(k);
        if (line >= 0 && line < times.size() && times.at(line) < 0)
            times[line] = recAt.at(match.at(k));
    }

    // A line the model slurred together with the next one has no first
    // character of its own; put it halfway to the next line it did hear.
    for (int k = 0; k < times.size(); ++k) {
        if (times.at(k) >= 0)
            continue;
        qint64 before = -1;
        qint64 after = -1;
        for (int p = k - 1; p >= 0; --p)
            if (times.at(p) >= 0) { before = times.at(p); break; }
        for (int p = k + 1; p < times.size(); ++p)
            if (times.at(p) >= 0) { after = times.at(p); break; }
        if (before >= 0 && after >= 0)
            times[k] = (before + after) / 2;
        else if (before >= 0)
            times[k] = before + 2000;
        else if (after >= 0)
            times[k] = std::max<qint64>(0, after - 2000);
        else
            times[k] = fallback.at(k);
    }

    for (int k = 0; k < times.size(); ++k) {
        if (times.at(k) < 0)
            times[k] = 0;
        if (k > 0 && times.at(k) < times.at(k - 1) + 300)
            times[k] = times.at(k - 1) + 300;
    }
    return times;
}

int Stt::scoreAgainst(const QString &heard, const QString &expected) const {
    const QString a = normalized(heard);
    const QString b = normalized(expected);
    if (a.isEmpty())
        return 0;

    const int n = a.size();
    const int m = b.size();
    QVector<int> previous(m + 1);
    QVector<int> current(m + 1);
    for (int j = 0; j <= m; ++j)
        previous[j] = j;
    for (int i = 1; i <= n; ++i) {
        current[0] = i;
        for (int j = 1; j <= m; ++j) {
            const int same = a.at(i - 1) == b.at(j - 1) ? 0 : 1;
            current[j] = std::min({previous[j - 1] + same, previous[j] + 1, current[j - 1] + 1});
        }
        previous = current;
    }
    const int distance = previous.at(m);
    const int longest = std::max(1, std::max(n, m));
    return std::clamp(100 - int(100.0 * distance / longest), 0, 100);
}

void Stt::transcribeSong(const QString &audioPath, qint64 duration,
                         const QList<LyricLine> &lyrics, const QString &identity) {
    m_lyrics = lyrics;
    m_identity = identity;
    m_expected.clear();
    m_line = -1;
    start(audioPath, duration, true);
}

void Stt::transcribeClip(const QString &audioPath, qint64 duration,
                         const QString &expected, int line) {
    m_lyrics.clear();
    m_identity.clear();
    m_expected = expected;
    m_line = line;
    start(audioPath, duration, false);
}

void Stt::start(const QString &audioPath, qint64 duration, bool song) {
    if (m_busy)
        return;
    if (!available()) {
        fail(tr("The speech model is not installed. Run uta-install-stt."));
        return;
    }
    if (!QFileInfo::exists(audioPath)) {
        fail(tr("There is no audio to listen to."));
        return;
    }

    m_mode = song ? Mode::Song : Mode::Clip;
    m_audio = audioPath;
    m_duration = duration;
    m_progress = 0;
    m_stderr.clear();
    m_converting = false;
    setBusy(true);

    const QString cache = cacheDirectory();
    QDir().mkpath(cache);

    if (song) {
        const QString key = cacheKey(audioPath);
        m_base = cache + "/" + key;
        m_wav = m_base + ".wav";
        if (QFileInfo::exists(m_base + ".json")) {
            readTranscript();
            return;
        }
    } else {
        m_base = temporaryBase();
        m_wav = m_base + ".wav";
    }

    if (QFileInfo::exists(m_wav) && QFileInfo(m_wav).size() > 44) {
        startWhisper();
        return;
    }

    m_converting = true;
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyRead, this, [this] {
        m_stderr += QString::fromUtf8(m_process->readAllStandardOutput());
    });
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &Stt::finished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(tr("Could not start ffmpeg."));
    });

    m_process->start("ffmpeg", {"-hide_banner", "-loglevel", "error", "-y",
                                "-i", audioPath, "-ar", "16000", "-ac", "1",
                                "-c:a", "pcm_s16le", m_wav});
}

void Stt::startWhisper() {
    m_converting = false;
    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
    QFile::remove(m_base + ".json");

    m_process = new QProcess(this);
    m_process->setWorkingDirectory(root() + "/bin");
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("LD_LIBRARY_PATH", root() + "/bin" + ":" + env.value("LD_LIBRARY_PATH"));
    m_process->setProcessEnvironment(env);

    connect(m_process, &QProcess::readyRead, this, [this] {
        const QString chunk = QString::fromUtf8(m_process->readAllStandardOutput());
        m_stderr += chunk;

        // Whisper prints one line per segment as it goes. The last stamp is
        // the best estimate of where it is in the song.
        static const QRegularExpression stamp(R"(\(?(\d{2}):(\d{2}):(\d{2})\.(\d{3}))");
        const auto match = stamp.match(chunk);
        if (match.hasMatch() && m_duration > 0) {
            const qint64 at = match.captured(1).toLongLong() * 3600000
                              + match.captured(2).toLongLong() * 60000
                              + match.captured(3).toLongLong() * 1000
                              + match.captured(4).toLongLong();
            setProgress(int(std::min<qint64>(99, at * 100 / m_duration)));
        }
        static const QRegularExpression percent(R"(progress\s*=\s*(\d+)%)");
        if (const auto progress = percent.match(chunk); progress.hasMatch())
            setProgress(progress.captured(1).toInt());
    });
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &Stt::finished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(tr("Could not start the speech model."));
    });

    const int threads = std::clamp(QThread::idealThreadCount() - 1, 2, 8);
    const QString model = m_mode == Mode::Clip ? clipModelPath() : modelPath();
    const QStringList args{"-m", model, "-f", m_wav, "-l", "ja",
                           "-t", QString::number(threads), "-ml", "30",
                           "-oj", "-ojf", "-bo", "1", "-bs", "1", "-nf",
                           "-of", m_base};
    m_process->start(binaryPath(), args);
}

void Stt::finished(int code, int status) {
    if (!m_process)
        return;
    m_stderr += QString::fromUtf8(m_process->readAllStandardOutput());
    m_process->deleteLater();
    m_process = nullptr;

    if (status != QProcess::NormalExit || code != 0) {
        QString detail = m_stderr.trimmed();
        const int lastLine = detail.lastIndexOf('\n');
        if (lastLine >= 0)
            detail = detail.mid(lastLine + 1);
        fail(tr("The speech model stopped: %1")
                 .arg(detail.isEmpty() ? tr("exit code %1").arg(code) : detail));
        return;
    }

    if (m_converting) {
        startWhisper();
        return;
    }
    readTranscript();
}

void Stt::readTranscript() {
    QFile file(m_base + ".json");
    if (!file.open(QIODevice::ReadOnly)) {
        fail(tr("The speech model left no transcript."));
        return;
    }
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError) {
        fail(tr("The transcript could not be read: %1").arg(error.errorString()));
        return;
    }
    const QVariantList segments = document.object().value("transcription").toArray().toVariantList();
    if (segments.isEmpty()) {
        fail(tr("The speech model heard nothing."));
        return;
    }

    QString text;
    for (const auto &value : segments) {
        const QString part = value.toMap().value("text").toString().trimmed();
        if (part.isEmpty() || isHallucination(part))
            continue;
        if (!text.isEmpty())
            text += " ";
        text += part;
    }

    if (m_mode == Mode::Song) {
        const QVector<qint64> times = alignTimes(m_lyrics, segments);
        QVariantList values;
        for (const qint64 time : times)
            values.append(time);
        setProgress(100);
        setBusy(false);
        emit aligned(m_identity, values, text.trimmed());
        return;
    }

    QFile::remove(m_base + ".json");
    QFile::remove(m_wav);
    if (text.trimmed().isEmpty()) {
        fail(tr("I did not hear anything in that recording."));
        return;
    }
    const int score = scoreAgainst(text, m_expected);
    setProgress(100);
    setBusy(false);
    emit heard(text.trimmed(), score, m_line);
}

void Stt::fail(const QString &message) {
    if (m_process) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_converting = false;
    setBusy(false);
    emit failed(message);
}

void Stt::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    if (!busy)
        m_converting = false;
    emit busyChanged();
}

void Stt::setProgress(int progress) {
    const int bounded = std::clamp(progress, 0, 100);
    if (m_progress == bounded)
        return;
    m_progress = bounded;
    emit progressChanged();
}
