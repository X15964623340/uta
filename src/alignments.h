#pragma once

#include <QList>
#include <QString>
#include <QVector>

// Timings the speech model worked out for a song, kept apart from the .lrc so
// the user's file is never rewritten. The key is the same one annotations use:
// the lyrics path, or the link for a song that came from the web.
class Alignments {
public:
    explicit Alignments(const QString &directory = {});

    QString directory() const { return m_directory; }

    // One start time per lyric line, or empty when this song has not been
    // listened to yet. A count that no longer matches the lyrics is ignored,
    // because the file was edited since.
    QVector<qint64> forSong(const QString &key, int lines) const;

    bool save(const QString &key, const QVector<qint64> &times);

    static QString defaultDirectory();

private:
    QString path(const QString &key) const;

    QString m_directory;
};
