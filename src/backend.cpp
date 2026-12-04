#include "backend.h"

#include <QAudioOutput>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace {

// Pages that carry a song, not a file. A link from these is worth reading for
// its title, but nothing more: streaming the audio out of them is not ours to
// do, and the app never does it.
bool isPageHost(const QString &host) {
    static const QStringList kHosts{
        "music.163.com", "163cn.tv", "y.music.163.com", "y.qq.com", "i.y.qq.com",
        "c.y.qq.com", "music.qq.com", "youtube.com", "youtu.be", "bilibili.com",
        "b23.tv", "open.spotify.com", "spotify.link", "soundcloud.com",
        "music.apple.com", "kugou.com", "kuwo.cn", "douyin.com", "v.douyin.com"};
    const QString bare = host.startsWith("www.") ? host.mid(4) : host;
    for (const auto &known : kHosts) {
        if (bare == known || bare.endsWith("." + known))
            return true;
    }
    return false;
}

QString decodeEntities(QString text) {
    text.replace("&amp;", "&").replace("&quot;", "\"").replace("&#39;", "'")
        .replace("&lt;", "<").replace("&gt;", ">").replace("&nbsp;", " ");
    return text;
}

QString pageTitleOf(const QString &html) {
    static const QRegularExpression kMeta(
        R"(<meta[^>]+(?:property|name)=["']og:title["'][^>]+content=["']([^"']+)["'])",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kMetaReversed(
        R"(<meta[^>]+content=["']([^"']+)["'][^>]+(?:property|name)=["']og:title["'])",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kTitle(R"(<title[^>]*>([^<]*)</title>)",
                                           QRegularExpression::CaseInsensitiveOption);

    for (const auto *re : {&kMeta, &kMetaReversed}) {
        const auto match = re->match(html);
        if (match.hasMatch())
            return decodeEntities(match.captured(1)).trimmed();
    }
    const auto match = kTitle.match(html);
    if (match.hasMatch())
        return decodeEntities(match.captured(1)).trimmed();
    return {};
}

// Page titles read "song - artist - single - 网易云音乐", in some order and
// with a site name at the end. Take the first two parts that are names.
struct PageName {
    QString title;
    QString artist;
};

bool isSiteWord(const QString &word) {
    static const QStringList kWords{"网易云音乐", "網易雲音樂", "QQ音乐", "QQ音樂", "哔哩哔哩",
                                    "YouTube", "Spotify", "单曲", "單曲", "歌曲", "MV",
                                    "官方", "Official"};
    for (const auto &known : kWords)
        if (word.compare(known, Qt::CaseInsensitive) == 0)
            return true;
    return false;
}

PageName pageNameOf(const QString &raw) {
    static const QRegularExpression kSeparators(R"(\s[-–—]\s|\s[|｜]\s|[｜|])");
    QStringList parts = raw.split(kSeparators);
    while (parts.size() > 1 && isSiteWord(parts.last().trimmed()))
        parts.removeLast();
    PageName name;
    name.title = parts.value(0).trimmed();
    if (parts.size() > 1 && !isSiteWord(parts.at(1).trimmed()))
        name.artist = parts.at(1).trimmed();
    return name;
}

// "願い～あの頃のキミへ～（祈愿～致那时候的你～）" is one song, and the
// parenthetical is a translation, not part of the name.
QString withoutAlias(QString title) {
    static const QRegularExpression kAlias(R"(\s*[（(][^）)]*[）)]\s*$)");
    title.remove(kAlias);
    return title.trimmed();
}

// Some pages — a label, an archive, an artist's own site — publish the file
// themselves. If so, that address is a legitimate direct link and is used.
QUrl audioUrlInPage(const QString &html, const QUrl &base) {
    static const QRegularExpression kOg(
        R"(<meta[^>]+(?:property|name)=["']og:audio(:url)?["'][^>]+content=["']([^"']+)["'])",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kOgReversed(
        R"(<meta[^>]+content=["']([^"']+)["'][^>]+(?:property|name)=["']og:audio(:url)?["'])",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kTag(R"(<(?:audio|source)[^>]+src=["']([^"']+)["'])",
                                         QRegularExpression::CaseInsensitiveOption);

    QString found;
    for (const auto *re : {&kOg, &kOgReversed}) {
        const auto match = re->match(html);
        if (match.hasMatch()) {
            found = decodeEntities(match.captured(2)).trimmed();
            break;
        }
    }
    if (found.isEmpty()) {
        const auto match = kTag.match(html);
        if (match.hasMatch())
            found = decodeEntities(match.captured(1)).trimmed();
    }
    if (found.isEmpty())
        return {};

    const QUrl url = base.resolved(QUrl(found));
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https"))
        return {};
    return url;
}

QString plain(const QString &text) {
    QString out = text.toLower();
    out.remove(QRegularExpression(R"([\s\p{P}\p{S}])"));
    return out;
}

const QStringList kAudioSuffixes{"mp3", "flac", "m4a", "ogg", "opus", "wav", "aac"};

bool looksLikeAudio(const QUrl &url) {
    return kAudioSuffixes.contains(QFileInfo(url.path()).suffix().toLower());
}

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
      m_store(statePath.isEmpty() ? QString() : statePath + "/annotations"),
      m_alignments(statePath.isEmpty() ? QString() : statePath + "/alignments") {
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

    // Reading a line uses a second player, so the song keeps its own position.
    connect(&m_voice, &Voice::busyChanged, this, &Backend::readingChanged);
    connect(&m_voice, &Voice::speakingChanged, this, &Backend::readingChanged);
    connect(&m_voice, &Voice::finished, this, &Backend::resumeAfterReading);
    connect(&m_voice, &Voice::failed, this, [this](const QString &message) {
        setNotice(message);
        resumeAfterReading();
    });

    // The alignment runs in the background; the window only shows its progress.
    connect(&m_stt, &Stt::busyChanged, this, [this] {
        emit aligningChanged();
        emit alignProgressChanged();
    });
    connect(&m_stt, &Stt::progressChanged, this, &Backend::alignProgressChanged);
    connect(&m_stt, &Stt::aligned, this, [this](const QString &identity,
                                               const QVariantList &values,
                                               const QString &text) {
        QVector<qint64> times;
        times.reserve(values.size());
        for (const auto &value : values)
            times.append(value.toLongLong());
        m_sttSong = false;
        emit aligningChanged();
        emit alignProgressChanged();
        m_alignments.save(identity, times);
        if (identity != m_lyricsIdentity) {
            setNotice(tr("The other song is aligned and its new timings are saved."));
            return;
        }
        applyAlignment(identity, times);
        setNotice(tr("Aligned %n line(s) with the local speech model.", "", times.size()));
    });
    connect(&m_stt, &Stt::failed, this, [this](const QString &message) {
        m_sttSong = false;
        emit aligningChanged();
        emit alignProgressChanged();
        setNotice(message);
    });
    connect(&m_stt, &Stt::heard, this, [this](const QString &text, int score, int line) {
        Q_UNUSED(line);
        setNotice(tr("Heard “%1” — %2% of the line.").arg(text).arg(score));
    });

    connect(&m_recorder, &Recorder::recordingChanged, this, &Backend::listeningChanged);
    connect(&m_recorder, &Recorder::recorded, this, [this](const QString &path, qint64 duration) {
        if (m_lines.isEmpty() || m_currentLine < 0 || m_currentLine >= m_lines.size())
            return;
        setNotice(tr("Listening to you…"));
        m_stt.transcribeClip(path, duration, Voice::spokenText(lineText(m_currentLine)), m_currentLine);
    });
    connect(&m_recorder, &Recorder::failed, this, [this](const QString &message) {
        setNotice(message);
    });

    // Polling the player's position is steadier than its own signal, which
    // arrives in bursts, and it keeps the highlighted line honest.
    m_tick.setInterval(60);
    connect(&m_tick, &QTimer::timeout, this, &Backend::tick);
    m_tick.start();

    m_rescan.setSingleShot(true);
    m_rescan.setInterval(350);
    connect(&m_rescan, &QTimer::timeout, this, [this] { scan(); });

    m_folder = libraryPath.isEmpty()
                   ? QStandardPaths::writableLocation(QStandardPaths::MusicLocation)
                   : libraryPath;
    scan();
}

Backend::~Backend() {
    m_voice.stop();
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

    m_voice.stop();
    m_recorder.cancel();
    m_resumeAfterReading = false;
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
        // Built-in songs are reading pages: no audio, no timeline. Space and
        // the arrow keys walk the lines instead.
        const auto built = Songs::load(song.builtinId);
        m_title = built.title;
        m_artist = built.artist;
        for (int i = 0; i < built.texts.size(); ++i) {
            m_lyrics.append(LyricLine{i * 1000, built.texts.at(i)});
            const QString gloss = built.glosses.value(i);
            if (!gloss.isEmpty())
                m_annotations.insert(QString::number(i), QVariantMap{{"text", QString()}, {"gloss", gloss}});
        }
        setNotice("");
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

    // Timings the speech model worked out last time win over the file's own
    // estimate; the .lrc stays as the user wrote it.
    if (const auto times = m_alignments.forSong(identity, m_lyrics.size()); !times.isEmpty())
        for (int i = 0; i < m_lyrics.size(); ++i)
            m_lyrics[i].time = times.at(i);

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

QString Backend::urlInText(const QString &text) {
    static const QRegularExpression kUrl(R"(https?://[^\s"'<>()\[\]{}，。！？、；：]+)");
    const auto match = kUrl.match(text);
    if (!match.hasMatch())
        return {};
    QString url = match.captured(0);
    while (!url.isEmpty() && QString(".,;:!?)]}").contains(url.back()))
        url.chop(1);
    return url;
}

bool Backend::isMusicPage(const QUrl &url) {
    return isPageHost(url.host());
}

QString Backend::clipboardText() const {
    return QGuiApplication::clipboard()->text().left(4000).trimmed();
}

QString Backend::clipboardUrl() const {
    return urlInText(clipboardText());
}

bool Backend::pasteClipboard() {
    const QString url = clipboardUrl();
    if (url.isEmpty()) {
        setNotice(tr("The clipboard has no link in it."));
        return false;
    }
    return openUrl(url);
}

bool Backend::openUrl(const QString &text) {
    const QString found = urlInText(text);
    const QUrl url = QUrl::fromUserInput(found.isEmpty() ? text.trimmed() : found);
    if (!url.isValid() || url.host().isEmpty()
        || (url.scheme() != "http" && url.scheme() != "https")) {
        setNotice(tr("That is not a web address."));
        return false;
    }

    if (isLyricsUrl(url)) {
        Track track;
        track.remoteLyrics = url;
        track.title = QFileInfo(url.fileName()).completeBaseName();
        track.artist = tr("From a link");
        m_links.append(track);
        setNotice("");
        scan();
        openByKey(keyOf(track));
        return true;
    }

    if (looksLikeAudio(url)) {
        addAudioLink(url);
        return true;
    }

    // No file suffix: it may be a song page or an extensionless stream. Ask
    // for the content type before deciding.
    if (isMusicPage(url)) {
        fetchPage(url);
        return true;
    }
    probeUrl(url);
    return true;
}

void Backend::openByKey(const QString &key) {
    for (int i = 0; i < m_songs.size(); ++i) {
        if (keyOf(m_songs.at(i)) == key) {
            if (i != m_index)
                load(i);
            return;
        }
    }
}

void Backend::probeUrl(const QUrl &url) {
    if (m_probeReply) {
        m_probeReply->abort();
        m_probeReply->deleteLater();
        m_probeReply = nullptr;
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "uta/0.1");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_net.head(request);
    m_probeReply = reply;
    setNotice(tr("Looking at the link…"));

    QTimer::singleShot(8000, this, [reply] {
        if (reply && reply->isRunning())
            reply->abort();
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        if (m_probeReply == reply)
            m_probeReply = nullptr;

        const QString type = reply->header(QNetworkRequest::ContentTypeHeader)
                                 .toString().toLower();
        // A page announces itself; a stream does not. Anything else keeps the
        // old behaviour and is handed to the player as-is.
        if (reply->error() == QNetworkReply::NoError && type.startsWith("text/html")) {
            fetchPage(url);
            return;
        }
        addAudioLink(url);
    });
}

void Backend::addAudioLink(const QUrl &url, const QString &title, const QString &artist) {
    Track track;
    track.remoteAudio = url;
    track.remoteLyrics = lyricsUrlFor(url);
    track.title = title.isEmpty() ? QFileInfo(url.fileName()).completeBaseName() : title;
    track.artist = artist.isEmpty() ? tr("From a link") : artist;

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
    openByKey(keyOf(track));
}

int Backend::localMatch(const QString &pageTitle) const {
    const PageName name = pageNameOf(pageTitle);
    const QString full = plain(name.title);
    const QString bare = plain(withoutAlias(name.title));
    if (full.size() < 2)
        return -1;

    int loose = -1;
    for (int i = 0; i < m_songs.size(); ++i) {
        const Track &song = m_songs.at(i);
        if (song.lyricsPath.isEmpty() || !song.hasAudio())
            continue;
        const QString have = plain(song.title);
        if (have == full || (!bare.isEmpty() && have == bare))
            return i;
        if (loose < 0 && have.size() >= 3
            && (have.contains(full) || full.contains(have)
                || (!bare.isEmpty() && (have.contains(bare) || bare.contains(have)))))
            loose = i;
    }
    return loose;
}

void Backend::fetchPage(const QUrl &url) {
    if (m_pageReply) {
        m_pageReply->abort();
        m_pageReply->deleteLater();
        m_pageReply = nullptr;
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "uta/0.1");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QPointer<QNetworkReply> reply = m_net.get(request);
    m_pageReply = reply;
    setNotice(tr("Reading the link…"));

    QTimer::singleShot(10000, this, [reply] {
        if (reply && reply->isRunning())
            reply->abort();
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        if (!reply)
            return;
        reply->deleteLater();
        if (m_pageReply == reply)
            m_pageReply = nullptr;
        if (reply->error() != QNetworkReply::NoError) {
            setNotice(tr("That link did not answer."));
            return;
        }

        // Only the name is taken from the page: the audio and the lyrics stay
        // with their owners.
        const QString html = QString::fromUtf8(reply->readAll().left(300000));
        const QString raw = pageTitleOf(html);
        const PageName name = pageNameOf(raw);

        // The page may hand out the file itself; take it and play, since that
        // is a plain address the owner published, not something pried loose.
        if (const QUrl audio = audioUrlInPage(html, url); audio.isValid()) {
            addAudioLink(audio, name.title, name.artist);
            return;
        }

        if (name.title.isEmpty()) {
            setNotice(tr("That link did not name a song."));
            return;
        }

        const int index = localMatch(raw);
        if (index >= 0) {
            load(index);
            setNotice(tr("This is a page link — \"%1\" is in your folder, so it is playing.").arg(m_title));
            return;
        }
        if (name.artist.isEmpty())
            setNotice(tr("That is a page, not an audio link. \"%1\" is not in %2 yet.")
                          .arg(name.title, m_folder));
        else
            setNotice(tr("That is a page, not an audio link. \"%1\" by %2 is not in %3 yet.")
                          .arg(name.title, name.artist, m_folder));
    });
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
    if (m_recorder.recording())
        m_recorder.cancel();
    // Space is the user taking over; a reading that is still going should not
    // start the song again when it ends, or talk over it.
    if (m_voice.busy() || m_voice.speaking())
        m_voice.stop();
    m_resumeAfterReading = false;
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

void Backend::speakCurrent() {
    if (m_lines.isEmpty() || m_currentLine < 0 || m_currentLine >= m_lines.size())
        return;
    const QString text = lineText(m_currentLine);
    if (Voice::spokenText(text).trimmed().isEmpty())
        return;
    if (!m_voice.available()) {
        setNotice(tr("The Japanese voice is not installed. Run uta-install-voice."));
        return;
    }

    m_resumeAfterReading = playing();
    if (playing())
        m_player.pause();
    m_voice.speak(text);
}

void Backend::resumeAfterReading() {
    if (!m_resumeAfterReading)
        return;
    m_resumeAfterReading = false;
    if (current().hasAudio() && !playing())
        m_player.play();
}

void Backend::alignSong() {
    if (m_recorder.recording()) {
        setNotice(tr("Stop the recording first."));
        return;
    }
    if (m_stt.busy()) {
        setNotice(tr("The speech model is still working."));
        return;
    }
    if (m_lyrics.isEmpty()) {
        setNotice(tr("Write or load the lyrics first, so there is something to align."));
        return;
    }
    if (!m_stt.available()) {
        setNotice(tr("The speech model is not installed. Run uta-install-stt."));
        return;
    }
    if (current().audioPath.isEmpty()) {
        setNotice(tr("Aligning needs a song file on this computer, not a link."));
        return;
    }

    // Eight threads transcribing while the song plays makes both stutter.
    if (playing())
        m_player.pause();
    m_sttSong = true;
    m_sttIdentity = m_lyricsIdentity;
    setNotice(tr("Listening to the song…"));
    emit aligningChanged();
    m_stt.transcribeSong(current().audioPath, m_duration, m_lyrics, m_lyricsIdentity);
}

void Backend::readAlong() {
    if (m_recorder.recording()) {
        m_recorder.stop();
        return;
    }
    if (m_stt.busy()) {
        setNotice(tr("The speech model is still working."));
        return;
    }
    if (m_lines.isEmpty() || m_currentLine < 0 || m_currentLine >= m_lines.size()) {
        setNotice(tr("There is no line to read."));
        return;
    }
    if (!m_stt.available()) {
        setNotice(tr("The speech model is not installed. Run uta-install-stt."));
        return;
    }

    // Recording the song playing through the speakers would hear both.
    if (playing())
        m_player.pause();
    m_recorder.start();
    if (m_recorder.recording())
        setNotice(tr("Read the line, then press S to stop."));
}

void Backend::applyAlignment(const QString &identity, const QVector<qint64> &times) {
    if (identity != m_lyricsIdentity || times.size() != m_lyrics.size())
        return;
    for (int i = 0; i < m_lyrics.size(); ++i)
        m_lyrics[i].time = times.at(i);
    m_currentLine = std::clamp(m_currentLine, 0, int(m_lyrics.size()) - 1);
    rebuild();
    emit linesChanged();
    emit currentLineChanged();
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

QString Backend::annotateText(const QString &text) const {
    if (!m_annotator.available() || text.trimmed().isEmpty())
        return text;
    const QString annotated = m_annotator.annotate(text);
    return annotated.isEmpty() ? text : annotated;
}

int Backend::annotateSong() {
    if (!m_annotator.available()) {
        setNotice(tr("No reading engine found. See the README for the local MeCab step."));
        return 0;
    }

    int done = 0;
    for (int i = 0; i < m_lyrics.size(); ++i) {
        const QString raw = m_lyrics.at(i).text;
        if (raw.contains('{'))
            continue;
        const QString annotated = m_annotator.annotate(raw);
        if (annotated.isEmpty() || annotated == raw || !annotated.contains('{'))
            continue;
        const QString gloss = m_annotations.value(QString::number(i)).toMap().value("gloss").toString();
        if (!m_store.save(m_lyricsIdentity, i, annotated, gloss)) {
            setNotice(tr("The reading for that line could not be saved."));
            break;
        }
        m_annotations.insert(QString::number(i), QVariantMap{{"text", annotated}, {"gloss", gloss}});
        ++done;
    }

    if (done > 0) {
        rebuild();
        emit linesChanged();
        setNotice(tr("Readings added to %1 lines.").arg(done));
    } else {
        setNotice(tr("Every line already has readings."));
    }
    return done;
}

void Backend::commitLine(int index, const QString &text, const QString &gloss) {
    if (index < 0 || index >= m_lyrics.size())
        return;
    if (!m_store.save(m_lyricsIdentity, index, text, gloss)) {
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
