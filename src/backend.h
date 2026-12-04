#pragma once

#include <QList>
#include <QMediaPlayer>
#include <QPointer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QTimer>

#include "annotate.h"
#include "alignments.h"
#include "annotations.h"
#include "lyrics.h"
#include "recorder.h"
#include "stt.h"
#include "song.h"
#include "voice.h"

class QAudioOutput;
class QNetworkReply;
class QFileSystemWatcher;
class QTimer;

// One song in the library: a built-in reading page, the lyrics and audio a
// folder held, or a pair of links played straight off the web.
struct Track {
    QString title;
    QString artist;
    QString lyricsPath;
    QString audioPath;
    QString builtinId;
    QUrl remoteAudio;
    QUrl remoteLyrics;

    bool builtin() const { return !builtinId.isEmpty(); }
    bool remote() const { return remoteAudio.isValid() || remoteLyrics.isValid(); }
    bool hasAudio() const { return !audioPath.isEmpty() || remoteAudio.isValid(); }
};

// The app's one job: keep a song's lyrics in step with its music, one line at a
// time, with readings the user adds themselves. Everything that touches the
// disk, the audio device, or the annotations lives here; Main.qml only draws it.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged)
    Q_PROPERTY(int index READ index NOTIFY songChanged)
    Q_PROPERTY(QString title READ title NOTIFY songChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY songChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY songChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool looping READ looping NOTIFY loopingChanged)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(int currentLine READ currentLine NOTIFY currentLineChanged)
    Q_PROPERTY(QVariantList lines READ lines NOTIFY linesChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(bool reading READ reading NOTIFY readingChanged)
    Q_PROPERTY(bool aligning READ aligning NOTIFY aligningChanged)
    Q_PROPERTY(int alignProgress READ alignProgress NOTIFY alignProgressChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY listeningChanged)

public:
    explicit Backend(const QString &libraryPath = {}, const QString &statePath = {}, QObject *parent = nullptr);
    ~Backend() override;

    QVariantList tracks() const { return m_tracks; }
    int index() const { return m_index; }
    QString title() const { return m_title; }
    QString artist() const { return m_artist; }
    QString folder() const { return m_folder; }
    bool hasAudio() const { return current().hasAudio(); }
    bool playing() const { return m_player.playbackState() == QMediaPlayer::PlayingState; }
    bool looping() const { return m_looping; }
    qint64 position() const { return m_position; }
    qint64 duration() const { return m_duration; }
    int currentLine() const { return m_currentLine; }
    QVariantList lines() const { return m_lines; }
    QString notice() const { return m_notice; }
    bool reading() const { return m_voice.busy() || m_voice.speaking(); }
    bool voiceReady() const { return m_voice.available(); }
    bool aligning() const { return m_sttSong && m_stt.busy(); }
    int alignProgress() const { return aligning() ? m_stt.progress() : 0; }
    bool listening() const { return m_recorder.recording(); }

    // Called with the command line's argument: a folder to read, or one song.
    void openPath(const QString &path);

public slots:
    Q_INVOKABLE void loadSong(int index);
    Q_INVOKABLE void playPause();
    Q_INVOKABLE void goToLine(int index, bool play);
    Q_INVOKABLE void stepLine(int delta);
    Q_INVOKABLE void seekRatio(double ratio);
    Q_INVOKABLE void toggleLoop();
    Q_INVOKABLE void commitLine(int index, const QString &text, const QString &gloss);
    Q_INVOKABLE QString lineText(int index) const;
    Q_INVOKABLE QString lineGloss(int index) const;

    // Read the current line in a local Japanese voice. If the song is playing
    // it pauses first, and picks up where it left off when the line ends.
    Q_INVOKABLE void speakCurrent();

    // Listen to the whole song with the local speech model, then move the
    // known lines onto the times it heard. The .lrc itself is not touched.
    Q_INVOKABLE void alignSong();
    Q_INVOKABLE bool sttReady() const { return m_stt.available(); }

    // Record the current line from the microphone, then ask the speech model
    // how much of it it could hear. S starts and stops the recording.
    Q_INVOKABLE void readAlong();

    // Readings from the local engine: one line for the editor, or the whole
    // song at once. Lines that already carry {…} are left alone.
    Q_INVOKABLE bool annotatorReady() const { return m_annotator.available(); }
    Q_INVOKABLE QString annotateText(const QString &text) const;
    Q_INVOKABLE int annotateSong();

    // Re-read the folder when a .lrc was edited in place; file watchers only
    // see the directory change, not the text inside a file.
    Q_INVOKABLE void rescan() { scan(); }

    // A web address for the audio, or for a .lrc, opens as one more song. When
    // the audio comes from a link, the lyrics are looked for beside it.
    Q_INVOKABLE bool openUrl(const QString &text);
    static QUrl lyricsUrlFor(const QUrl &media);
    static bool isLyricsUrl(const QUrl &url);

    // A share sheet usually gives a sentence with a link inside it; this digs
    // the first http(s) address out of that.
    static QString urlInText(const QString &text);
    static bool isMusicPage(const QUrl &url);

    Q_INVOKABLE QString clipboardText() const;
    Q_INVOKABLE QString clipboardUrl() const;
    Q_INVOKABLE bool pasteClipboard();

signals:
    void tracksChanged();
    void songChanged();
    void folderChanged();
    void playingChanged();
    void loopingChanged();
    void positionChanged();
    void durationChanged();
    void currentLineChanged();
    void linesChanged();
    void noticeChanged();
    void readingChanged();
    void aligningChanged();
    void alignProgressChanged();
    void listeningChanged();

private:
    void scan(const QString &select = QString());
    void load(int index);
    void rebuild();
    void tick();
    void setNotice(const QString &notice);
    void fetchLyrics(const QUrl &url, const QString &identity);
    void fetchPage(const QUrl &url);
    int localMatch(const QString &pageTitle) const;
    void probeUrl(const QUrl &url);
    void openByKey(const QString &key);
    void addAudioLink(const QUrl &url, const QString &title = {}, const QString &artist = {});
    const Track &current() const;
    void resumeAfterReading();
    void applyAlignment(const QString &identity, const QVector<qint64> &times);

    Voice m_voice;
    Stt m_stt;
    Recorder m_recorder;
    bool m_resumeAfterReading = false;

    QList<Track> m_songs;
    QVariantList m_tracks;
    int m_index = -1;
    QString m_title, m_artist, m_folder, m_notice;
    QList<LyricLine> m_lyrics;
    QVariantList m_lines;
    Annotations m_store;
    Alignments m_alignments;
    Annotator m_annotator;
    QVariantMap m_annotations;
    bool m_looping = false;
    qint64 m_position = 0, m_duration = 0;
    // A seek asked for before the media finished loading is held until it does,
    // otherwise the player drops it on play.
    qint64 m_pendingPosition = -1;
    int m_currentLine = -1;
    QString m_lyricsIdentity;
    bool m_sttSong = false;
    QString m_sttIdentity;
    QList<Track> m_links;
    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_reply;
    QPointer<QNetworkReply> m_pageReply;
    QPointer<QNetworkReply> m_probeReply;

    QMediaPlayer m_player;
    QAudioOutput *m_audio = nullptr;
    QTimer m_tick;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer m_rescan;
};
