#include "lyrics.h"

#include <QRegularExpression>
#include <QStringList>
#include <QVector>
#include <algorithm>

namespace {

// [mm:ss], [mm:ss.xx], [mm:ss.xxx], and the odd [mm:ss:xx].
const QRegularExpression &stampPattern() {
    static const QRegularExpression pattern(R"(\[(\d+):(\d{1,2})(?:[.:](\d{1,3}))?\])");
    return pattern;
}

qint64 stampMilliseconds(const QRegularExpressionMatch &match) {
    QString fraction = match.captured(3);
    if (fraction.size() == 1)
        fraction += "00";
    else if (fraction.size() == 2)
        fraction += "0";
    fraction = fraction.left(3);
    return match.captured(1).toLongLong() * 60000 + match.captured(2).toLongLong() * 1000
           + fraction.toLongLong();
}

} // namespace

QList<LyricLine> Lyrics::parse(const QString &lrc, QString *title, QString *artist) {
    QList<LyricLine> lines;
    qint64 offset = 0;

    static const QRegularExpression metadata(R"(^\[([A-Za-z]+):([^\]]*)\])");

    for (const auto &raw : lrc.split('\n')) {
        QString line = raw.trimmed();
        if (line.isEmpty())
            continue;

        // A metadata tag sits alone on its line; a timestamp line may hold
        // several stamps, which all share the same text.
        if (const auto match = metadata.match(line); match.hasMatch()) {
            const QString key = match.captured(1).toLower();
            const QString value = match.captured(2).trimmed();
            if (key == "ti" && title && title->isEmpty()) *title = value;
            else if (key == "ar" && artist && artist->isEmpty()) *artist = value;
            else if (key == "offset") offset = value.toLongLong();
            continue;
        }

        QVector<qint64> times;
        while (true) {
            const auto match = stampPattern().match(line);
            if (!match.hasMatch() || match.capturedStart() != 0)
                break;
            times.append(stampMilliseconds(match));
            line.remove(0, match.capturedLength());
        }

        if (times.isEmpty() || line.trimmed().isEmpty())
            continue;
        for (const auto time : times)
            lines.append(LyricLine{time, line.trimmed()});
    }

    for (auto &line : lines) {
        line.time += offset;
        if (line.time < 0)
            line.time = 0;
    }
    std::stable_sort(lines.begin(), lines.end(),
                     [](const LyricLine &a, const LyricLine &b) { return a.time < b.time; });
    return lines;
}

QVariantList Lyrics::runs(const QString &text) {
    QVariantList runs;
    QString plain;
    auto flush = [&] {
        if (plain.isEmpty())
            return;
        runs.append(QVariantMap{{"text", plain}, {"reading", QString()}});
        plain.clear();
    };

    for (int i = 0; i < text.size(); ++i) {
        if (text.at(i) == '{') {
            const int close = text.indexOf('}', i);
            if (close > 0) {
                const QString inside = text.mid(i + 1, close - i - 1);
                const QString base = inside.section('|', 0, 0).trimmed();
                const QString reading = inside.section('|', 1, 1).trimmed();
                if (!base.isEmpty()) {
                    flush();
                    runs.append(QVariantMap{{"text", base}, {"reading", reading}});
                    i = close;
                    continue;
                }
            }
        }
        plain.append(text.at(i));
    }
    flush();
    return runs;
}

int Lyrics::indexAt(const QList<LyricLine> &lines, qint64 position) {
    int low = 0, high = lines.size() - 1, found = -1;
    while (low <= high) {
        const int middle = (low + high) / 2;
        if (lines.at(middle).time <= position) {
            found = middle;
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return found;
}
