#include "annotate.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QStringList>

namespace {

bool isKana(QChar c) {
    const ushort u = c.unicode();
    return (u >= 0x3041 && u <= 0x309F) || (u >= 0x30A1 && u <= 0x30FF);
}

bool isKanji(QChar c) {
    const ushort u = c.unicode();
    return (u >= 0x4E00 && u <= 0x9FFF) || (u >= 0x3400 && u <= 0x4DBF)
           || (u >= 0xF900 && u <= 0xFAFF) || u == 0x3005;  // 々 counts
}

bool hasKanji(const QString &text) {
    for (const QChar c : text)
        if (isKanji(c))
            return true;
    return false;
}

} // namespace

Annotator::Annotator() {
    // A copy kept beside the app's data, then a system install, in that order.
    const QString root = qEnvironmentVariable("UTA_MECAB_ROOT");
    const QString local = QDir::homePath() + "/.local/share/uta/engine";
    const QString base = root.isEmpty() ? local : root;
    if (QFileInfo::exists(base + "/bin/mecab") && QFileInfo(base + "/dic/ipadic").isDir()) {
        m_bin = base + "/bin/mecab";
        m_dic = base + "/dic/ipadic";
        m_lib = base + "/lib";
        if (QFileInfo::exists(base + "/etc/mecabrc"))
            m_rc = base + "/etc/mecabrc";
        return;
    }

    m_bin = QStandardPaths::findExecutable("mecab");
    if (m_bin.isEmpty())
        return;
    for (const auto &candidate : {QStringLiteral("/usr/lib/mecab/dic/ipadic"),
                                  QStringLiteral("/usr/share/mecab/dic/ipadic")}) {
        if (QFileInfo(candidate).isDir()) {
            m_dic = candidate;
            break;
        }
    }
}

QString Annotator::toHiragana(const QString &katakana) {
    QString out = katakana;
    for (int i = 0; i < out.size(); ++i) {
        const ushort u = out.at(i).unicode();
        if (u >= 0x30A1 && u <= 0x30F6)
            out[i] = QChar(ushort(u - 0x60));
    }
    return out;
}

QString Annotator::annotate(const QString &line) const {
    if (m_bin.isEmpty() || line.trimmed().isEmpty())
        return {};

    QStringList args{"-Ochasen"};
    if (!m_dic.isEmpty()) {
        args << "-d" << m_dic;
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!m_rc.isEmpty())
        env.insert("MECABRC", m_rc);
    if (!m_lib.isEmpty()) {
        const QString old = env.value("LD_LIBRARY_PATH");
        env.insert("LD_LIBRARY_PATH", old.isEmpty() ? m_lib : m_lib + ":" + old);
    }

    QProcess process;
    process.setProcessEnvironment(env);
    process.start(m_bin, args);
    if (!process.waitForStarted(1500))
        return {};
    process.write(line.toUtf8());
    process.write("\n");
    process.closeWriteChannel();
    if (!process.waitForFinished(4000)) {
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return {};
    return rubyFromChasen(QString::fromUtf8(process.readAllStandardOutput()));
}

QString Annotator::rubyFromChasen(const QString &output) {
    QString text;
    for (const auto &row : output.split('\n')) {
        if (row == "EOS" || row.isEmpty())
            continue;
        const auto columns = row.split('\t');
        if (columns.size() < 2)
            continue;
        const QString surface = columns.at(0);
        const QString reading = columns.at(1);
        if (surface.isEmpty())
            continue;

        if (!hasKanji(surface) || reading.isEmpty() || reading == "*") {
            text += surface;
            continue;
        }

        const QString hira = toHiragana(reading);
        if (hasKanji(hira) || !isKana(hira.at(0))) {
            text += surface;
            continue;
        }

        // 食べ / たべ keeps べ outside the ruby; お金 / おかね keeps お in front.
        int prefix = 0;
        while (prefix < surface.size() && prefix < hira.size()
               && isKana(surface.at(prefix)) && surface.at(prefix) == hira.at(prefix))
            ++prefix;
        int suffix = 0;
        while (suffix < surface.size() - prefix && suffix < hira.size() - prefix
               && isKana(surface.at(surface.size() - 1 - suffix))
               && surface.at(surface.size() - 1 - suffix) == hira.at(hira.size() - 1 - suffix))
            ++suffix;

        const QString core = surface.mid(prefix, surface.size() - prefix - suffix);
        const QString coreReading = hira.mid(prefix, hira.size() - prefix - suffix);
        if (core.isEmpty() || coreReading.isEmpty() || !hasKanji(core)) {
            text += surface;
            continue;
        }
        text += surface.left(prefix) + "{" + core + "|" + coreReading + "}"
                + surface.right(suffix);
    }
    return text;
}
