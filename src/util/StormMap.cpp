// SPDX-License-Identifier: GPL-3.0-or-later
#include "util/StormMap.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace ttc::StormMap {

namespace {
bool shown = false;

QString folder() {
    const QString dir =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/storm";
    QDir().mkpath(dir);
    return dir;
}

QByteArray resource(const QString& name) {
    QFile f(":/storm/" + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool write(const QString& name, const QByteArray& data) {
    QSaveFile f(folder() + "/" + name);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}
} // namespace

void writeStrikes(const LightningWatch& watch) {
    if (!shown) return;
    const QDateTime last = watch.lastData();
    QByteArray js = "storm({feed:" + QByteArray::number(last.isValid() ? last.toSecsSinceEpoch() : 0)
                    + ",strikes:[";
    for (const LightningWatch::Strike& s : watch.strikes())
        js += "[" + QByteArray::number(s.lat, 'f', 2) + "," + QByteArray::number(s.lon, 'f', 2) + ","
              + QByteArray::number(s.when.toSecsSinceEpoch()) + "],";
    write("strikes.js", js + "]});\n");
}

void show(double lat, double lon, bool miles, const LightningWatch& watch) {
    shown = true;
    writeStrikes(watch);
    QByteArray page = resource("storm.html");
    page.replace("@@LAT@@", QByteArray::number(lat, 'f', 3));
    page.replace("@@LON@@", QByteArray::number(lon, 'f', 3));
    page.replace("@@MILES@@", miles ? "true" : "false");
    page.replace("@@STATES@@", resource("states.json"));
    if (write("storm.html", page))
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder() + "/storm.html"));
}

} // namespace ttc::StormMap
