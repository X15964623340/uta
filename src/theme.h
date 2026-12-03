#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

// The app's palette: warm cream and near-black ink in the light, the same
// warmth inverted in the dark, with one coral accent, close to Claude's own
// colors. It stays independent of the desktop accent on purpose — the app is a
// reading surface and should look the same whatever theme is active. Only the
// corner rounding follows Hyprland. On first run the mode follows the
// desktop's background; after that it is whatever the reader last chose.
class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY changed)
    Q_PROPERTY(QString canvas READ canvas NOTIFY changed)
    Q_PROPERTY(QString rail READ rail NOTIFY changed)
    Q_PROPERTY(QString surface READ surface NOTIFY changed)
    Q_PROPERTY(QString ink READ ink NOTIFY changed)
    Q_PROPERTY(QString muted READ muted NOTIFY changed)
    Q_PROPERTY(QString faint READ faint NOTIFY changed)
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString accentInk READ accentInk NOTIFY changed)
    Q_PROPERTY(QString hairline READ hairline NOTIFY changed)
    Q_PROPERTY(QString scrim READ scrim NOTIFY changed)
    Q_PROPERTY(qreal scrimOpacity READ scrimOpacity NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(QString serif READ serif CONSTANT)
    Q_PROPERTY(QString sans READ sans CONSTANT)
    Q_PROPERTY(QString mono READ mono CONSTANT)

public:
    explicit Theme(QObject *parent = nullptr, const QString &hyprctl = {},
                   const QString &settingsFile = {});
    ~Theme() override;

    bool dark() const { return m_dark; }
    void setDark(bool dark);

    QString canvas() const { return m_dark ? "#262624" : "#FAF9F5"; }
    QString rail() const { return m_dark ? "#1F1E1D" : "#F1EFE7"; }
    QString surface() const { return m_dark ? "#30302E" : "#FFFFFF"; }
    QString ink() const { return m_dark ? "#F0EEE6" : "#141413"; }
    QString muted() const { return m_dark ? "#A8A49A" : "#6F6D64"; }
    QString faint() const { return m_dark ? "#736F66" : "#A3A199"; }
    QString accent() const { return m_dark ? "#E08A6B" : "#D97757"; }
    QString accentInk() const { return m_dark ? "#141413" : "#211E1A"; }
    QString hairline() const { return m_dark ? "#3B3936" : "#E3E0D6"; }
    // A veil over the page behind a dialog: ink on paper in the light, plain
    // black in the dark, where a cream veil would only wash the page out.
    QString scrim() const { return m_dark ? "#000000" : "#141413"; }
    qreal scrimOpacity() const { return m_dark ? 0.55 : 0.06; }
    int radius() const { return m_radius; }

    static QString serifFamily();
    static QString sansFamily();
    static QString monoFamily();
    QString serif() const { return serifFamily(); }
    QString sans() const { return sansFamily(); }
    QString mono() const { return monoFamily(); }

    // The desktop's own background, used once to pick the first mode.
    static bool systemPrefersDark();

signals:
    void changed();

private:
    void refreshRounding();
    void persist();

    QString m_hyprctl;
    QString m_settingsFile;
    bool m_dark = false;
    bool m_settingsLoaded = false;
    int m_radius = 0;
    QProcess m_roundingProcess;
    QTimer m_roundingPoll, m_roundingTimeout;
};
