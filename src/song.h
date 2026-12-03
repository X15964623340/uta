#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// A song that ships with the app: lyrics and meanings, no audio file at all.
// The app makes no sound of its own; these are pages to read and to look at.
struct BuiltinSong {
    QString id;
    QString title;
    QString artist;
    QStringList texts;
    QStringList glosses;
};

namespace Songs {

// Every song compiled into the binary, in the order the rail lists them.
QList<BuiltinSong> all();

// One song by its id; empty lyrics when the id is unknown.
BuiltinSong load(const QString &id);

}
