#include "annotations.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

Annotations::Annotations(const QString &directory)
    : m_directory(directory.isEmpty() ? defaultDirectory() : directory) {
    QDir().mkpath(m_directory);
}

QString Annotations::defaultDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/uta/annotations";
}

QString Annotations::path(const QString &lyricsPath) const {
    // The lyrics path is the identity of a song: the same file moved keeps its
    // annotations only if the user moves the sidecar, so hash the path as given.
    const QString hash = QCryptographicHash::hash(lyricsPath.toUtf8(), QCryptographicHash::Sha1).toHex();
    return m_directory + "/" + hash + ".json";
}

QVariantMap Annotations::forSong(const QString &lyricsPath) const {
    QFile file(path(lyricsPath));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    QVariantMap lines;
    for (auto it = object.begin(); it != object.end(); ++it)
        lines.insert(it.key(), it.value().toObject().toVariantMap());
    return lines;
}

bool Annotations::save(const QString &lyricsPath, int line, const QString &text, const QString &gloss) {
    QVariantMap lines = forSong(lyricsPath);
    if (text.trimmed().isEmpty() && gloss.trimmed().isEmpty()) {
        lines.remove(QString::number(line));
    } else {
        lines.insert(QString::number(line),
                     QVariantMap{{"text", text}, {"gloss", gloss}});
    }

    QDir().mkpath(m_directory);
    QSaveFile file(path(lyricsPath));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject::fromVariantMap(lines)).toJson(QJsonDocument::Compact));
    return file.commit();
}
