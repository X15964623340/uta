#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

// The app's palette: warm cream, near-black ink, and one coral accent, close to
// Claude's own colors. It stays fixed on purpose — the app is a reading surface,
// and it should look the same whatever desktop theme is active. Only the corner
// rounding follows Hyprland, so its panels sit flush with every other window.
class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString canvas READ canvas CONSTANT)
    Q_PROPERTY(QString rail READ rail CONSTANT)
    Q_PROPERTY(QString surface READ surface CONSTANT)
    Q_PROPERTY(QString ink READ ink CONSTANT)
    Q_PROPERTY(QString muted READ muted CONSTANT)
    Q_PROPERTY(QString faint READ faint CONSTANT)
    Q_PROPERTY(QString accent READ accent CONSTANT)
    Q_PROPERTY(QString accentInk READ accentInk CONSTANT)
    Q_PROPERTY(QString hairline READ hairline CONSTANT)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(QString serif READ serif CONSTANT)
    Q_PROPERTY(QString sans READ sans CONSTANT)
    Q_PROPERTY(QString mono READ mono CONSTANT)

public:
    explicit Theme(QObject *parent = nullptr, const QString &hyprctl = {});
    ~Theme() override;

    QString canvas() const { return "#FAF9F5"; }
    QString rail() const { return "#F1EFE7"; }
    QString surface() const { return "#FFFFFF"; }
    QString ink() const { return "#141413"; }
    QString muted() const { return "#6F6D64"; }
    QString faint() const { return "#A3A199"; }
    QString accent() const { return "#D97757"; }
    QString accentInk() const { return "#211E1A"; }
    QString hairline() const { return "#E3E0D6"; }
    int radius() const { return m_radius; }

    static QString serifFamily();
    static QString sansFamily();
    static QString monoFamily();
    QString serif() const { return serifFamily(); }
    QString sans() const { return sansFamily(); }
    QString mono() const { return monoFamily(); }

signals:
    void changed();

private:
    void refreshRounding();

    QString m_hyprctl;
    int m_radius = 0;
    QProcess m_roundingProcess;
    QTimer m_roundingPoll, m_roundingTimeout;
};
