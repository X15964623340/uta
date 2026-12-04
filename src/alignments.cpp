#include "alignments.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

Alignments::Alignments(const QString &directory)
    : m_directory(directory.isEmpty() ? defaultDirectory() : directory) {
    QDir().mkpath(m_directory);
}

QString Alignments::defaultDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/uta/alignments";
}

QString Alignments::path(const QString &key) const {
    const QString hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex();
    return m_directory + "/" + hash + ".json";
}

QVector<qint64> Alignments::forSong(const QString &key, int lines) const {
    QFile file(path(key));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonArray array = QJsonDocument::fromJson(file.readAll()).array();
    if (array.size() != lines)
        return {};

    QVector<qint64> times;
    times.reserve(array.size());
    for (const auto &value : array)
        times.append(qint64(value.toDouble()));
    return times;
}

bool Alignments::save(const QString &key, const QVector<qint64> &times) {
    QJsonArray array;
    for (const qint64 time : times)
        array.append(double(time));

    QDir().mkpath(m_directory);
    QSaveFile file(path(key));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(array).toJson(QJsonDocument::Compact));
    return file.commit();
}
