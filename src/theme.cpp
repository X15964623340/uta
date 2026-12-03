// Corner tracking follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {

// Omarchy ships Noto's CJK families; the fallbacks cover a machine without
// them, and Qt then picks whatever the fontconfig default is.
QString pick(const std::initializer_list<const char *> &candidates, const char *fallback) {
    const QStringList families = QFontDatabase::families();
    for (const auto *candidate : candidates)
        if (families.contains(QLatin1String(candidate)))
            return QString(candidate);
    return QString::fromLatin1(fallback);
}

} // namespace

QString Theme::serifFamily() {
    static const QString family = pick({"Noto Serif CJK JP", "Noto Serif JP", "Source Han Serif JP"}, "serif");
    return family;
}

QString Theme::sansFamily() {
    static const QString family = pick({"Noto Sans CJK JP", "Noto Sans JP", "Inter"}, "sans-serif");
    return family;
}

QString Theme::monoFamily() {
    static const QString family = pick({"iA Writer Mono S", "JetBrainsMono NF", "IBM Plex Mono"}, "monospace");
    return family;
}

Theme::Theme(QObject *parent, const QString &hyprctl) : QObject(parent) {
    // Hyprland's decoration:rounding can be changed by a theme or by hand, so
    // ask hyprctl for the effective value rather than reading its config.
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl
               : !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")
                   ? QStandardPaths::findExecutable("hyprctl") : QString();

    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if (code != 0 || status != QProcess::NormalExit || !value.isDouble() || value.toInt(-1) < 0)
            return;
        if (value.toInt() != m_radius) {
            m_radius = value.toInt();
            emit changed();
        }
    });

    m_roundingPoll.setInterval(1000);
    connect(&m_roundingPoll, &QTimer::timeout, this, &Theme::refreshRounding);
    if (!m_hyprctl.isEmpty()) {
        m_roundingPoll.start();
        refreshRounding();
    }
}

Theme::~Theme() {
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingProcess.kill();
        m_roundingProcess.waitForFinished(1000);
    }
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty() || m_roundingProcess.state() != QProcess::NotRunning)
        return;
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}
