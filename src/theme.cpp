// Corner tracking follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QDir>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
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

bool Theme::systemPrefersDark() {
    QFile file(QDir::homePath() + "/.local/state/omarchy/current/theme/colors.toml");
    if (!file.open(QIODevice::ReadOnly))
        return false;
    static const QRegularExpression kBackground(
        R"re(^background\s*=\s*"#([0-9a-fA-F]{6}))re", QRegularExpression::MultilineOption);
    const auto match = kBackground.match(QString::fromUtf8(file.readAll()));
    if (!match.hasMatch())
        return false;
    const QString hex = match.captured(1);
    const int r = hex.mid(0, 2).toInt(nullptr, 16);
    const int g = hex.mid(2, 2).toInt(nullptr, 16);
    const int b = hex.mid(4, 2).toInt(nullptr, 16);
    // Rec. 709 luma; a dark wallpaper means the reader is in a dark room.
    return 0.2126 * r + 0.7152 * g + 0.0722 * b < 118;
}

Theme::Theme(QObject *parent, const QString &hyprctl, const QString &settingsFile)
    : QObject(parent), m_settingsFile(settingsFile) {
    {
        // QSettings is not copyable, so the two constructors cannot be merged
        // through a ternary.
        if (m_settingsFile.isEmpty()) {
            QSettings settings(QStringLiteral("uta"), QStringLiteral("uta"));
            if (settings.contains("appearance/dark"))
                m_dark = settings.value("appearance/dark").toBool();
            else
                m_dark = systemPrefersDark();
        } else {
            QSettings settings(m_settingsFile, QSettings::IniFormat);
            if (settings.contains("appearance/dark"))
                m_dark = settings.value("appearance/dark").toBool();
            else
                m_dark = systemPrefersDark();
        }
        m_settingsLoaded = true;
    }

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

void Theme::setDark(bool dark) {
    if (m_dark == dark)
        return;
    m_dark = dark;
    persist();
    emit changed();
}

void Theme::persist() {
    if (!m_settingsLoaded)
        return;
    if (m_settingsFile.isEmpty()) {
        QSettings settings(QStringLiteral("uta"), QStringLiteral("uta"));
        settings.setValue("appearance/dark", m_dark);
    } else {
        QSettings settings(m_settingsFile, QSettings::IniFormat);
        settings.setValue("appearance/dark", m_dark);
    }
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty() || m_roundingProcess.state() != QProcess::NotRunning)
        return;
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}
