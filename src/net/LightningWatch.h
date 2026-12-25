// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointF>
#include <QStringList>
#include <QTimer>
#include <QVector>

namespace ttc {

struct LightningStatus {
    enum Level { Off, NoData, Clear, Near, Close };
    Level level = Off;
    double km = 0;                      // nearest strike, Near and Close only
    int bearingDeg = 0;
    QDateTime when;
};

// Lightning around the station from NOAA's GOES lightning mapper: public
// files on AWS, one per 20 s, about 20 s old. Each file covers the whole
// hemisphere, so the station's position never leaves this machine. A
// convenience, never protection: the satellite misses some strikes and places
// the rest within several miles.
class LightningWatch : public QObject {
    Q_OBJECT
public:
    static constexpr double kNearKm  = 96.6;     // 60 mi: amber
    static constexpr double kCloseKm = 48.3;     // 30 mi: red
    static constexpr double kKeepKm  = 1300;     // the storm map's reach
    static constexpr int kHoldSecs   = 30 * 60;  // all-clear after this long
    static constexpr int kRecentSecs = 10 * 60;  // "now", as opposed to "14m ago"
    static constexpr int kStaleSecs  = 5 * 60;

    struct Strike { double lat, lon, km; QDateTime when; };

    explicit LightningWatch(QObject* parent = nullptr);
    static bool available();            // built with HDF5
    void setStation(double lat, double lon);
    void clearStation();
    void setEnabled(bool on);

    LightningStatus status(const QDateTime& now) const;
    const QVector<Strike>& strikes() const { return strikes_; }
    QDateTime lastData() const { return lastData_; }

    // One file's worth: points are (lon, lat).
    void addStrikes(const QDateTime& when, const QVector<QPointF>& points);

    static bool readStrikes(const QByteArray& file, QVector<QPointF>& points);
    static QDateTime keyTime(const QString& key);
    static QString satelliteFor(double lat, double lon);   // "19", "18" or none

signals:
    void updated();

private:
    void restart();
    void poll();
    void fetch(const QString& key);
    void prune(const QDateTime& now);
    bool stormAround() const;

    QNetworkAccessManager nam_;
    QTimer timer_;
    QVector<Strike> strikes_;
    QString sat_, lastKey_;
    QDateTime started_, lastData_, lastPoll_;
    double lat_ = 0, lon_ = 0;
    bool located_ = false, enabled_ = false;
    quint64 gen_ = 0;                   // drops replies from before a restart
};

} // namespace ttc
