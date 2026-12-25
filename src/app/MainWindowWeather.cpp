// SPDX-License-Identifier: GPL-3.0-or-later
// The clock's weather line: conditions, the lightning warning, and its clicks
// (temperature = °F/°C, the rest = the storm map in the browser).
#include "MainWindow.h"
#include "ui/ControlPanel.h"
#include "util/StormMap.h"

#include <QStatusBar>
#include <QtMath>

namespace ttc {

namespace {
const QColor kPlain(0x7f, 0xb8, 0xff), kAmber(0xff, 0xb8, 0x4d), kRed(0xff, 0x5c, 0x5c);

// TTC_LTGSIM=<miles>,<bearing>[,<age s>]: one made-up strike, for screenshots.
void simulateStrike(LightningWatch& watch, double lat, double lon) {
    const QStringList v = qEnvironmentVariable("TTC_LTGSIM").split(',');
    if (v.size() < 2) return;
    const double deg = v[0].toDouble() / 69.09, dir = qDegreesToRadians(v[1].toDouble());
    watch.addStrikes(QDateTime::currentDateTimeUtc().addSecs(-v.value(2).toInt()),
                     {QPointF(lon + deg * qSin(dir) / qCos(qDegreesToRadians(lat)),
                              lat + deg * qCos(dir))});
}
} // namespace

void MainWindow::setupWeatherUi() {
    connect(&weather_, &WeatherClient::updated, this, &MainWindow::showWeatherLine);
    connect(&weather_, &WeatherClient::located, this, [this](double lat, double lon) {
        if (stationPos_ == QPointF(lon, lat)) return;
        stationPos_ = QPointF(lon, lat);
        lightning_.setStation(lat, lon);
        simulateStrike(lightning_, lat, lon);
    });
    connect(&weather_, &WeatherClient::unlocated, this, [this] {
        stationPos_.reset();
        lightning_.clearStation();
    });
    connect(&lightning_, &LightningWatch::updated, this, [this] {
        showWeatherLine();
        StormMap::writeStrikes(lightning_);
    });
    connect(panel_, &ControlPanel::temperatureClicked, this, [this] {
        WeatherClient::toggleTempUnit();
        showWeatherLine();
    });
    connect(panel_, &ControlPanel::weatherClicked, this, [this] {
        if (stationPos_)
            StormMap::show(stationPos_->y(), stationPos_->x(), WeatherClient::miles(), lightning_);
        else
            statusBar()->showMessage("storm map: set your grid or ZIP in Setup", 6000);
    });
    weather_.start();
}

void MainWindow::showWeatherLine() {
    const QString temp = weather_.tempText(), wind = weather_.windText();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const LightningStatus l = lightning_.status(now);

    // A warning takes the wind's place, so the line never grows; the wind
    // moves to the tooltip.
    QString rest = wind, note;
    QColor color = kPlain;
    if (l.level == LightningStatus::Near || l.level == LightningStatus::Close) {
        static const char* pts[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        const bool mi = WeatherClient::miles();
        const int age = int(l.when.secsTo(now) / 60);
        rest = QString::fromUtf8("⚡ %1 %2 %3").arg(qRound(mi ? l.km * 0.621371 : l.km))
                   .arg(mi ? "mi" : "km").arg(pts[((l.bearingDeg + 22) % 360) / 45]);
        if (age * 60 >= LightningWatch::kRecentSecs) rest += QString(" %1m ago").arg(age);
        color = l.level == LightningStatus::Close ? kRed : kAmber;
        note = "Lightning (NOAA satellite); clears after 30 quiet minutes";
        if (!wind.isEmpty()) note += "\nWind " + wind;
    } else if (l.level == LightningStatus::NoData) {
        rest += QString::fromUtf8("  ⚡?");
        note = "Lightning feed is silent: no warnings";
    } else if (l.level == LightningStatus::Clear) {
        note = QString("No lightning within %1 (NOAA satellite)")
                   .arg(WeatherClient::miles() ? "60 mi" : "97 km");
    } else {
        note = "Lightning watch is off";
    }

    QStringList tip{note};
    const WeatherData d = weather_.data();
    if (d.valid()) tip << QString("Open-Meteo · %1 · %2").arg(weather_.source(), d.when);
    tip << QString::fromUtf8("Click the temperature for °F / °C, the rest for the storm map");
    panel_->setWeather(temp, rest, color, tip.join('\n'));
}

} // namespace ttc
