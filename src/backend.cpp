#include "backend.h"

#include <QAudioOutput>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace {

const QStringList kAudioSuffixes{"mp3", "flac", "m4a", "ogg", "opus", "wav", "aac"};

// A library is a folder of .lrc files, at most three levels deep so a music
// folder organised by artist still reads.
void collectLyrics(const QString &folder, int depth, QStringList *paths) {
    if (depth > 3)
        return;
    const QDir dir(folder);
    for (const auto &entry : dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name))
        if (entry.suffix().compare("lrc", Qt::CaseInsensitive) == 0)
            paths->append(entry.absoluteFilePath());
    for (const auto &entry : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (entry.fileName().startsWith('.'))
            continue;
        collectLyrics(entry.absoluteFilePath(), depth + 1, paths);
    }
}

QString readText(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readAll());
}

QString keyOf(const Track &track) {
    if (track.builtin())
        return "builtin:" + track.builtinId;
    if (track.remote())
        return "link:" + (track.remoteLyrics.isValid() ? track.remoteLyrics : track.remoteAudio).toString();
    return track.lyricsPath;
}

} // namespace

Backend::Backend(const QString &libraryPath, const QString &statePath, QObject *parent)
    : QObject(parent),
      m_store(statePath.isEmpty() ? QString() : statePath + "/annotations") {
    m_audio = new QAudioOutput(this);
    m_player.setAudioOutput(m_audio);

    connect(&m_player, &QMediaPlayer::playbackStateChanged, this, [this] { emit playingChanged(); });
    connect(&m_player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        m_duration = duration;
        emit durationChanged();
    });
    connect(&m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (m_pendingPosition < 0)
            return;
        if (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia
            || status == QMediaPlayer::BufferingMedia) {
            m_player.setPosition(m_pendingPosition);
            m_pendingPosition = -1;
        }
    });
    connect(&m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &message) {
        setNotice(tr("The audio did not play: %1").arg(message));
    });

    // Polling the player's position is steadier than its own signal, which
    // arrives in bursts, and it keeps the highlighted line honest.
    m_tick.setInterval(60);
    connect(&m_tick, &QTimer::timeout, this, &Backend::tick);
    m_tick.start();

    m_rescan.setSingleShot(true);
    m_rescan.setInterval(350);
    connect(&m_rescan, &QTimer::timeout, this, [this] { scan(); });

    m_audioCache = statePath.isEmpty()
                       ? QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/uta/audio"
                       : statePath + "/audio";

    m_folder = libraryPath.isEmpty()
                   ? QStandardPaths::writableLocation(QStandardPaths::MusicLocation)
                   : libraryPath;
    scan();
}

Backend::~Backend() {
    m_player.stop();
    m_player.setSource(QUrl());
}

const Track &Backend::current() const {
    static const Track none;
    if (m_index < 0 || m_index >= m_songs.size())
        return none;
    return m_songs.at(m_index);
}

void Backend::scan(const QString &select) {
    const QString keep = select.isEmpty() && m_index >= 0 ? keyOf(m_songs.at(m_index)) : select;

    // The folder's songs come after the built-in ones, sorted by title.
    QList<Track> files;
    QStringList paths;
    if (QFileInfo(m_folder).isDir())
        collectLyrics(m_folder, 0, &paths);

    for (const auto &path : paths) {
        const QString text = readText(path);
        if (text.isEmpty())
            continue;
        Track track;
        track.lyricsPath = path;
        QString title, artist;
        Lyrics::parse(text, &title, &artist);
        track.title = title.isEmpty() ? QFileInfo(path).completeBaseName() : title;
        track.artist = artist;
        const QString base = QFileInfo(path).path() + "/" + QFileInfo(path).completeBaseName();
        for (const auto &suffix : kAudioSuffixes) {
            const QString candidate = base + "." + suffix;
            if (QFileInfo::exists(candidate)) {
                track.audioPath = candidate;
                break;
            }
        }
        files.append(track);
    }
    std::sort(files.begin(), files.end(), [](const Track &a, const Track &b) {
        return a.title.localeAwareCompare(b.title) < 0;
    });

    m_songs.clear();
    for (const auto &song : Songs::all()) {
        Track track;
        track.builtinId = song.id;
        track.title = song.title;
        track.artist = song.artist;
        m_songs.append(track);
    }
    for (const auto &track : files)
        m_songs.append(track);
    for (const auto &track : m_links)
        m_songs.append(track);

    m_tracks.clear();
    for (const auto &song : m_songs) {
        m_tracks.append(QVariantMap{{"title", song.title},
                                    {"artist", song.artist},
                                    {"hasAudio", song.hasAudio()},
                                    {"builtin", song.builtin()}});
    }
    emit tracksChanged();

    int index = 0;
    for (int i = 0; i < m_songs.size(); ++i) {
        if (!keep.isEmpty() && keyOf(m_songs.at(i)) == keep) {
            index = i;
            break;
        }
    }

    m_index = index;
    load(index);

    // A folder that gains or loses a file rescans itself; a new track dropped
    // in should not need a restart.
    if (!m_watcher) {
        m_watcher = new QFileSystemWatcher(this);
        connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_rescan.start(); });
    }
    const auto watched = m_watcher->directories();
    if (!watched.isEmpty())
        m_watcher->removePaths(watched);
    if (QFileInfo(m_folder).isDir())
        m_watcher->addPath(m_folder);
    emit folderChanged();
}

void Backend::load(int index) {
    if (index < 0 || index >= m_songs.size())
        return;

    m_player.stop();
    m_player.setSource(QUrl());
    m_position = 0;
    m_pendingPosition = -1;
    m_duration = 0;
    m_currentLine = 0;
    m_annotations.clear();
    m_lyrics.clear();

    const Track &song = m_songs.at(index);
    m_index = index;

    QString identity;
    if (song.builtin()) {
        // The built-in song carries its own timing: the same schedule draws the
        // lyrics and renders the backing track, so they cannot drift apart.
        const auto built = Songs::load(song.builtinId);
        m_title = built.title;
        m_artist = built.artist;
        const auto schedule = Synth::schedule(built);
        const auto times = Synth::millisecondTimes(schedule);
        for (int i = 0; i < built.texts.size(); ++i) {
            m_lyrics.append(LyricLine{times.value(i), built.texts.at(i)});
            const QString gloss = built.glosses.value(i);
            if (!gloss.isEmpty())
                m_annotations.insert(QString::number(i), QVariantMap{{"text", QString()}, {"gloss", gloss}});
        }
        setNotice("");
        const QString wav = Synth::ensureWav(built, m_audioCache);
        if (wav.isEmpty())
            setNotice(tr("The backing track for this song could not be written to the cache."));
        else
            m_player.setSource(QUrl::fromLocalFile(wav));
        identity = keyOf(song);
    } else if (song.remote()) {
        m_title = song.title;
        m_artist = song.artist;
        setNotice(tr("Fetching the lyrics…"));
        if (song.remoteAudio.isValid())
            m_player.setSource(song.remoteAudio);
        if (song.remoteLyrics.isValid())
            fetchLyrics(song.remoteLyrics, keyOf(song));
        else
            setNotice(tr("This link brought only audio — press E to write the words yourself."));
        identity = keyOf(song);
    } else {
        m_title = song.title;
        m_artist = song.artist;
        QString title, artist;
        m_lyrics = Lyrics::parse(readText(song.lyricsPath), &title, &artist);
        if (!title.isEmpty())
            m_title = title;
        if (!artist.isEmpty())
            m_artist = artist;
        setNotice("");
        if (song.hasAudio())
            m_player.setSource(QUrl::fromLocalFile(song.audioPath));
        identity = keyOf(song);
    }

    m_lyricsIdentity = identity;

    // Whatever the user has annotated for this song wins over the defaults.
    const auto saved = m_store.forSong(identity);
    for (auto it = saved.begin(); it != saved.end(); ++it)
        m_annotations.insert(it.key(), it.value());

    rebuild();
    emit songChanged();
    emit linesChanged();
    emit currentLineChanged();
    emit positionChanged();
    emit durationChanged();
}

bool Backend::isLyricsUrl(const QUrl &url) {
    return url.path().endsWith(".lrc", Qt::CaseInsensitive);
}

QUrl Backend::lyricsUrlFor(const QUrl &media) {
    const QString path = media.path();
    const int slash = path.lastIndexOf('/');
    if (slash < 0 || path.isEmpty())
        return {};
    QString base = path.mid(slash + 1);
    if (base.isEmpty())
        return {};
    const int dot = base.lastIndexOf('.');
    if (dot > 0)
        base = base.left(dot);
    QUrl lrc = media;
    lrc.setPath(path.left(slash + 1) + base + ".lrc");
    lrc.setQuery(QString());
    lrc.setFragment(QString());
    return lrc;
}

bool Backend::openUrl(const QString &text) {
    const QUrl url = QUrl::fromUserInput(text.trimmed());
    if (!url.isValid() || url.host().isEmpty()
        || (url.scheme() != "http" && url.scheme() != "https")) {
        setNotice(tr("That is not a web address."));
        return false;
    }

    Track track;
    const QString name = QFileInfo(url.fileName()).completeBaseName();
    if (isLyricsUrl(url)) {
        track.remoteLyrics = url;
        track.title = name;
    } else {
        track.remoteAudio = url;
        track.remoteLyrics = lyricsUrlFor(url);
        track.title = name;
    }
    track.artist = tr("From a link");

    for (int i = 0; i < m_links.size(); ++i) {
        if (keyOf(m_links.at(i)) == keyOf(track)) {
            m_links.removeAt(i);
            break;
        }
    }
    m_links.append(track);
    setNotice("");

    // Rebuild the rail, then open the link rather than the first song.
    scan();
    for (int i = 0; i < m_songs.size(); ++i) {
        if (keyOf(m_songs.at(i)) == keyOf(track)) {
            if (i != m_index)
                load(i);
            break;
        }
    }
    return true;
}

void Backend::fetchLyrics(const QUrl &url, const QString &identity) {
    if (m_reply) {
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "uta/0.1");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QPointer<QNetworkReply> reply = m_net.get(request);
    m_reply = reply;

    // A link that never answers should not leave the window waiting forever.
    QTimer::singleShot(12000, this, [reply] {
        if (reply && reply->isRunning())
            reply->abort();
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, identity] {
        if (!reply)
            return;
        reply->deleteLater();
        if (m_reply == reply)
            m_reply = nullptr;
        if (identity != m_lyricsIdentity)
            return;

        if (reply->error() != QNetworkReply::NoError) {
            setNotice(tr("The lyrics did not arrive: %1").arg(reply->errorString()));
            return;
        }
        const QByteArray body = reply->readAll();
        const QString text = QString::fromUtf8(body);
        QString title, artist;
        const auto parsed = Lyrics::parse(text, &title, &artist);
        if (parsed.isEmpty()) {
            setNotice(tr("This link holds no lyrics."));
            return;
        }
        m_lyrics = parsed;
        if (!title.isEmpty())
            m_title = title;
        if (!artist.isEmpty())
            m_artist = artist;
        setNotice("");
        rebuild();
        emit songChanged();
        emit linesChanged();
        emit currentLineChanged();
        emit durationChanged();
        emit positionChanged();
    });
}

void Backend::rebuild() {
    m_lines.clear();
    for (int i = 0; i < m_lyrics.size(); ++i) {
        const QVariantMap annotation = m_annotations.value(QString::number(i)).toMap();
        const QString annotated = annotation.value("text").toString();
        const QString text = annotated.trimmed().isEmpty() ? m_lyrics.at(i).text : annotated;
        m_lines.append(QVariantMap{{"time", m_lyrics.at(i).time},
                                   {"text", text},
                                   {"runs", Lyrics::runs(text)},
                                   {"gloss", annotation.value("gloss").toString()}});
    }
}

void Backend::tick() {
    if (!current().hasAudio())
        return;

    const qint64 position = m_player.position();
    if (position != m_position) {
        m_position = position;
        emit positionChanged();
    }

    if (!playing() || m_lyrics.isEmpty())
        return;

    const int found = Lyrics::indexAt(m_lyrics, position);
    const int line = found < 0 ? 0 : found;
    if (line != m_currentLine) {
        m_currentLine = line;
        emit currentLineChanged();
    }

    if (m_looping && m_currentLine >= 0 && m_currentLine < m_lyrics.size()) {
        const qint64 end = m_currentLine + 1 < m_lyrics.size() ? m_lyrics.at(m_currentLine + 1).time : m_duration;
        if (end > m_lyrics.at(m_currentLine).time && position >= end)
            m_player.setPosition(m_lyrics.at(m_currentLine).time);
    }
}

void Backend::openPath(const QString &path) {
    if (path.isEmpty())
        return;
    const QFileInfo info(path);
    if (info.isDir()) {
        m_folder = info.absoluteFilePath();
        scan();
        return;
    }
    if (!info.exists()) {
        setNotice(tr("Nothing at %1").arg(path));
        return;
    }

    QString lyrics = info.absoluteFilePath();
    if (info.suffix().compare("lrc", Qt::CaseInsensitive) != 0) {
        lyrics = info.absolutePath() + "/" + info.completeBaseName() + ".lrc";
        if (!QFileInfo::exists(lyrics)) {
            setNotice(tr("No .lrc file beside %1").arg(info.fileName()));
            return;
        }
    }
    m_folder = info.absolutePath();
    scan(lyrics);
}

void Backend::loadSong(int index) {
    if (index < 0 || index >= m_songs.size() || index == m_index)
        return;
    load(index);
}

void Backend::playPause() {
    if (m_lyrics.isEmpty())
        return;
    // Without audio the song is read, not sung: Space moves to the next line.
    if (!current().hasAudio()) {
        stepLine(1);
        return;
    }
    if (playing()) {
        m_player.pause();
        return;
    }
    if (m_duration > 0 && m_player.position() >= m_duration - 50)
        m_player.setPosition(0);
    m_player.play();
}

void Backend::goToLine(int index, bool play) {
    if (m_lyrics.isEmpty())
        return;
    const int line = std::clamp(index, 0, int(m_lyrics.size()) - 1);
    if (line != m_currentLine) {
        m_currentLine = line;
        emit currentLineChanged();
    }
    if (!current().hasAudio())
        return;
    m_position = m_lyrics.at(line).time;
    m_player.setPosition(m_position);
    if (m_player.mediaStatus() == QMediaPlayer::NoMedia || m_player.mediaStatus() == QMediaPlayer::LoadingMedia)
        m_pendingPosition = m_position;
    emit positionChanged();
    if (play && !playing())
        m_player.play();
}

void Backend::stepLine(int delta) {
    if (m_lyrics.isEmpty())
        return;
    const int from = m_currentLine < 0 ? 0 : m_currentLine;
    goToLine(from + delta, false);
}

void Backend::seekRatio(double ratio) {
    if (!current().hasAudio() || m_duration <= 0)
        return;
    const double clamped = std::clamp(ratio, 0.0, 1.0);
    m_position = std::min<qint64>(qint64(m_duration * clamped), m_duration - 1);
    m_player.setPosition(m_position);
    emit positionChanged();
}

void Backend::toggleLoop() {
    m_looping = !m_looping;
    emit loopingChanged();
}

void Backend::commitLine(int index, const QString &text, const QString &gloss) {
    if (index < 0 || index >= m_lyrics.size())
        return;
    if (!m_store.save(current().lyricsPath, index, text, gloss)) {
        setNotice(tr("The reading for that line could not be saved."));
        return;
    }
    if (text.trimmed().isEmpty() && gloss.trimmed().isEmpty())
        m_annotations.remove(QString::number(index));
    else
        m_annotations.insert(QString::number(index), QVariantMap{{"text", text}, {"gloss", gloss}});
    rebuild();
    emit linesChanged();
}

QString Backend::lineText(int index) const {
    if (index < 0 || index >= m_lines.size())
        return {};
    return m_lines.at(index).toMap().value("text").toString();
}

QString Backend::lineGloss(int index) const {
    if (index < 0 || index >= m_lines.size())
        return {};
    return m_lines.at(index).toMap().value("gloss").toString();
}

void Backend::setNotice(const QString &notice) {
    if (notice == m_notice)
        return;
    m_notice = notice;
    emit noticeChanged();
}
