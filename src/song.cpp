#include "song.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

const QStringList kSongIds{"hajimete", "yoruno", "amenoato"};

} // namespace

BuiltinSong Songs::load(const QString &id) {
    BuiltinSong song;
    song.id = id;

    QFile file(":/songs/" + id + ".json");
    if (!file.open(QIODevice::ReadOnly))
        return song;
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    song.title = object.value("title").toString();
    song.artist = object.value("artist").toString();
    for (const auto &line : object.value("lines").toArray()) {
        const QJsonObject entry = line.toObject();
        song.texts.append(entry.value("text").toString());
        song.glosses.append(entry.value("gloss").toString());
    }
    return song;
}

QList<BuiltinSong> Songs::all() {
    QList<BuiltinSong> songs;
    for (const auto &id : kSongIds) {
        const auto song = load(id);
        if (!song.texts.isEmpty())
            songs.append(song);
    }
    return songs;
}
