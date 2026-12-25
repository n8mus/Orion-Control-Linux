// SPDX-License-Identifier: GPL-3.0-or-later
// Lightning watch, offline: warning distances, ages, the all-clear, a silent
// feed, file names, and the HDF5 reader on a file written here. With
// `--file <f.nc>` it reads a real one; `--live <secs>` runs the real feed.
#include "net/LightningWatch.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTimeZone>
#include <cstdio>
#ifdef HAVE_HDF5
#include <hdf5.h>
#endif

using namespace ttc;
static int fails = 0;
static void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++fails;
}

#ifdef HAVE_HDF5
static QByteArray makeFile(const QVector<float>& lat, const QVector<float>& lon) {
    QTemporaryDir dir;
    const QString path = dir.filePath("t.nc");
    const hid_t f = H5Fcreate(path.toUtf8().constData(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    const auto put = [f](const char* name, const QVector<float>& v) {
        const hsize_t n = v.size();
        const hid_t sp = H5Screate_simple(1, &n, nullptr);
        const hid_t d = H5Dcreate2(f, name, H5T_IEEE_F32LE, sp, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
        if (n) H5Dwrite(d, H5T_NATIVE_FLOAT, H5S_ALL, H5S_ALL, H5P_DEFAULT, v.data());
        H5Dclose(d);
        H5Sclose(sp);
    };
    put("group_lat", lat);
    put("group_lon", lon);
    H5Fclose(f);
    QFile in(path);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
}
#endif

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    QVector<QPointF> pts;

    if (args.value(1) == "--file") {
        QFile f(args.value(2));
        if (!f.open(QIODevice::ReadOnly) || !LightningWatch::readStrikes(f.readAll(), pts)) return 1;
        std::printf("%lld points, first %.3f %.3f\n", qlonglong(pts.size()),
                    pts.isEmpty() ? 0 : pts[0].y(), pts.isEmpty() ? 0 : pts[0].x());
        return 0;
    }
    LightningWatch w;
    if (args.value(1) == "--live") {             // --live <secs> <lat> <lon>
        w.setStation(args.value(3, "40").toDouble(), args.value(4, "-85").toDouble());
        w.setEnabled(true);
        QTimer::singleShot(args.value(2, "30").toInt() * 1000, &app, [&] {
            const QDateTime now = QDateTime::currentDateTimeUtc();
            const auto s = w.status(now);
            std::printf("level %d  %.0f km %d deg  %lld strikes kept  data %lld s old\n", s.level,
                        s.km, s.bearingDeg, qlonglong(w.strikes().size()),
                        w.lastData().isValid() ? w.lastData().secsTo(now) : -1);
            app.exit(w.lastData().isValid() ? 0 : 1);
        });
        return app.exec();
    }

    check(LightningWatch::satelliteFor(43, -84) == "19", "Midwest reads GOES-East");
    check(LightningWatch::satelliteFor(47, -122) == "18", "Seattle reads GOES-West");
    check(LightningWatch::satelliteFor(51, 0).isEmpty(), "England is out of view");
    check(LightningWatch::satelliteFor(61, -150).isEmpty(), "Alaska is out of view");
    check(LightningWatch::keyTime("GLM-L2-LCFA/2026/359/14/OR_GLM-L2-LCFA_G19_s20263591451400_e2.nc")
              == QDateTime(QDate(2026, 12, 25), QTime(14, 51, 40), QTimeZone::utc()),
          "file name gives its time");

#ifdef HAVE_HDF5
    check(LightningWatch::readStrikes(makeFile({43.f, -999.f, 10.f}, {-84.f, -999.f, -60.f}), pts)
              && pts.size() == 2 && qAbs(pts[0].y() - 43) < 1e-4 && qAbs(pts[0].x() + 84) < 1e-4,
          "reads points, drops fill values");
    check(LightningWatch::readStrikes(makeFile({}, {}), pts) && pts.isEmpty(), "a file with no lightning");
    check(!LightningWatch::readStrikes("not a file", pts), "garbage refused");
    check(!LightningWatch::readStrikes(makeFile({1.f, 2.f}, {1.f}), pts), "mismatched lists refused");

    check(w.status(QDateTime::currentDateTimeUtc()).level == LightningStatus::Off, "off until enabled");
    // No event loop from here on, so the network never answers.
    w.setStation(43, -84);
    w.setEnabled(true);
    const QDateTime t0 = QDateTime::currentDateTimeUtc();
    check(w.status(t0).level == LightningStatus::Clear, "just started: no warning");
    check(w.status(t0.addSecs(301)).level == LightningStatus::NoData, "five minutes of nothing: no data");

    const auto north = [](double mi) { return QPointF(-84, 43 + mi / 69.09); };
    w.addStrikes(t0, {});
    check(w.status(t0.addSecs(60)).level == LightningStatus::Clear, "data without strikes: clear");
    w.addStrikes(t0, {north(70), north(900)});
    check(w.status(t0).level == LightningStatus::Clear && w.strikes().size() == 1,
          "70 mi does not warn; 900 mi is not kept");
    w.addStrikes(t0, {north(50)});
    auto s = w.status(t0);
    check(s.level == LightningStatus::Near && qAbs(s.km / 1.609344 - 50) < 1 && s.bearingDeg == 0,
          "50 mi north is amber");
    w.addStrikes(t0.addSecs(60), {QPointF(-84, 43 - 20 / 69.09), north(40)});
    s = w.status(t0.addSecs(60));
    check(s.level == LightningStatus::Close && qAbs(s.km / 1.609344 - 20) < 1 && s.bearingDeg == 180,
          "20 mi south is red, nearest wins");
    w.addStrikes(t0.addSecs(700), {north(55)});
    s = w.status(t0.addSecs(700));
    check(s.level == LightningStatus::Near && qAbs(s.km / 1.609344 - 55) < 1, "storm moves off: amber again");
    s = w.status(t0.addSecs(700 + 1200));
    check(s.level == LightningStatus::Near && s.when == t0.addSecs(700), "20 min later still warns, with its age");
    w.addStrikes(t0.addSecs(700 + 1801), {});
    check(w.status(t0.addSecs(700 + 1801)).level == LightningStatus::Clear, "clear after 30 quiet minutes");
    w.setEnabled(false);
    check(w.status(t0).level == LightningStatus::Off && w.strikes().isEmpty(), "switched off");
#else
    std::printf("built without HDF5: only the rules above were checked\n");
#endif
    std::printf("%s\n", fails ? "FAILED" : "PASS");
    return fails ? 1 : 0;
}
