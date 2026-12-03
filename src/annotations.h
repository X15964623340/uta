#pragma once

#include <QString>
#include <QVariantMap>

// Readings and translations the user types are kept in the app's own state
// directory, keyed by the song's lyrics path, so neither the .lrc nor the audio
// file is ever touched. Writes are atomic: beside the target, then renamed.
class Annotations {
public:
    explicit Annotations(const QString &directory = {});

    QString directory() const { return m_directory; }

    // One map per line index: {"text": …, "gloss": …}. Empty for a song the
    // user has not annotated yet.
    QVariantMap forSong(const QString &lyricsPath) const;

    // Replaces one line's text and meaning. An empty text and meaning remove
    // the entry, so the file keeps only what the user actually changed.
    bool save(const QString &lyricsPath, int line, const QString &text, const QString &gloss);

    static QString defaultDirectory();

private:
    QString path(const QString &lyricsPath) const;

    QString m_directory;
};
