#pragma once

#include <QList>
#include <QString>
#include <QVariantList>

// One line of a song: when it starts, and the text as the file wrote it, with
// readings marked {漢字|かんじ}. Parsing lives here, apart from the window, so
// it can be tested and so the text survives a round trip to the annotations.
struct LyricLine {
    qint64 time = 0;
    QString text;
};

namespace Lyrics {

// Reads an LRC file's text: [ti:] and [ar:] metadata, [offset:], one or more
// timestamps per line, and the line text after them. Empty lines (the gaps
// between verses) are dropped; the result is sorted by time.
QList<LyricLine> parse(const QString &lrc, QString *title = nullptr, QString *artist = nullptr);

// Splits a line into runs a ruby layout can stack: each run is {"text"} with
// an optional {"reading"}. Everything outside {…|…} accumulates into plain
// runs, so no text is ever lost.
QVariantList runs(const QString &text);

// The index of the line playing at a position, or -1 before the first one.
int indexAt(const QList<LyricLine> &lines, qint64 position);

}
