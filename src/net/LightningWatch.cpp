// SPDX-License-Identifier: GPL-3.0-or-later
#include "net/LightningWatch.h"
#include "util/Bearing.h"

#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QUrl>
#include <QUrlQuery>
#include <cmath>

#ifdef HAVE_HDF5
#include <hdf5.h>
#endif

namespace ttc {

namespace {
constexpr int kPollSecs = 20;
constexpr int kQuietPollSecs = 60;       // one file in three while nothing is near
constexpr int kBackfillSecs = 180;
constexpr double kStormKm = 400;         // closer than this: read every file

QString bucket(const QString& sat) {
    return QString("https://noaa-goes%1.s3.amazonaws.com/").arg(sat);
}

QString keyAt(const QString& sat, const QDateTime& t) {
    const QDate d = t.date();
    const QString day = QString("%1").arg(d.dayOfYear(), 3, 10, QChar('0'));
    return QString("GLM-L2-LCFA/%1/%2/%3/OR_GLM-L2-LCFA_G%4_s%1%2%5")
        .arg(d.year()).arg(day, t.toString("HH"), sat, t.toString("HHmmss"));
}

#ifdef HAVE_HDF5
bool readFloats(hid_t file, const char* name, QVector<float>& out) {
    const hid_t set = H5Dopen2(file, name, H5P_DEFAULT);
    if (set < 0) return false;
    const hid_t space = H5Dget_space(set);
    const hssize_t n = H5Sget_simple_extent_npoints(space);
    bool ok = n >= 0 && n < 5'000'000;
    if (ok) {
        out.resize(n);
        ok = n == 0 || H5Dread(set, H5T_NATIVE_FLOAT, H5S_ALL, H5S_ALL,
                               H5P_DEFAULT, out.data()) >= 0;
    }
    H5Sclose(space);
    H5Dclose(set);
    return ok;
}
#endif
} // namespace

LightningWatch::LightningWatch(QObject* parent) : QObject(parent) {
    timer_.setInterval(kPollSecs * 1000);
    connect(&timer_, &QTimer::timeout, this, &LightningWatch::poll);
}

bool LightningWatch::available() {
#ifdef HAVE_HDF5
    return true;
#else
    return false;
#endif
}

QString LightningWatch::satelliteFor(double lat, double lon) {
    if (std::abs(lat) > 52) return {};              // the mapper's edge
    if (lon >= -106 && lon <= -23) return "19";     // GOES-East, 75.2 W
    if (lon < -106 || lon > 171) return "18";       // GOES-West, 137 W
    return {};
}

void LightningWatch::setStation(double lat, double lon) {
    if (located_ && lat == lat_ && lon == lon_) return;
    lat_ = lat;
    lon_ = lon;
    located_ = true;
    restart();
}

void LightningWatch::clearStation() {
    if (!located_) return;
    located_ = false;
    restart();
}

void LightningWatch::setEnabled(bool on) {
    if (on == enabled_) return;
    enabled_ = on;
    restart();
}

void LightningWatch::restart() {
    ++gen_;
    timer_.stop();
    strikes_.clear();
    lastKey_.clear();
    lastData_ = lastPoll_ = QDateTime();
    sat_ = enabled_ && located_ && available() ? satelliteFor(lat_, lon_) : QString();
    started_ = QDateTime::currentDateTimeUtc();
    if (!sat_.isEmpty()) {
        timer_.start();
        poll();
    }
    emit updated();
}

bool LightningWatch::stormAround() const {
    for (const Strike& s : strikes_)
        if (s.km < kStormKm) return true;
    return false;
}

void LightningWatch::poll() {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    prune(now);
    emit updated();                              // ages and staleness move on
    const bool storm = stormAround();
    if (!storm && lastPoll_.isValid() && lastPoll_.secsTo(now) < kQuietPollSecs - 5) return;
    lastPoll_ = now;

    const QString from = std::max(lastKey_, keyAt(sat_, now.addSecs(-kBackfillSecs)));
    QUrl url(bucket(sat_));
    QUrlQuery q;
    q.addQueryItem("list-type", "2");
    q.addQueryItem("prefix", "GLM-L2-LCFA/");
    q.addQueryItem("start-after", from);
    q.addQueryItem("max-keys", "30");
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    const bool all = storm || lastKey_.isEmpty();
    QNetworkReply* r = nam_.get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, all, gen = gen_] {
        r->deleteLater();
        if (gen != gen_ || r->error() != QNetworkReply::NoError) return;
        static const QRegularExpression re("<Key>([^<]+\\.nc)</Key>");
        QStringList keys;
        auto it = re.globalMatch(QString::fromUtf8(r->readAll()));
        while (it.hasNext()) keys << it.next().captured(1);
        if (keys.isEmpty() || keys.last() <= lastKey_) return;
        lastKey_ = keys.last();
        if (!all) keys = {keys.last()};
        for (const QString& k : keys) fetch(k);
    });
}

void LightningWatch::fetch(const QString& key) {
    QNetworkRequest req(QUrl(bucket(sat_) + key));
    req.setTransferTimeout(20000);
    QNetworkReply* r = nam_.get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, key, gen = gen_] {
        r->deleteLater();
        if (gen != gen_ || r->error() != QNetworkReply::NoError) return;
        QVector<QPointF> points;
        const QDateTime when = keyTime(key);
        if (when.isValid() && readStrikes(r->readAll(), points)) addStrikes(when, points);
    });
}

void LightningWatch::addStrikes(const QDateTime& when, const QVector<QPointF>& points) {
    if (!lastData_.isValid() || when > lastData_) lastData_ = when;
    QSet<QPair<int, int>> seen;                  // a flash is many points; thin to ~2 mi
    for (const QPointF& p : points) {
        const QPair<int, int> cell(qRound(p.y() * 40), qRound(p.x() * 40));
        if (seen.contains(cell)) continue;
        const double km = bearing::distanceKm(lat_, lon_, p.y(), p.x());
        if (km > kKeepKm) continue;
        seen.insert(cell);
        strikes_.append({p.y(), p.x(), km, when});
    }
    emit updated();
}

void LightningWatch::prune(const QDateTime& now) {
    strikes_.removeIf([&](const Strike& s) { return s.when.secsTo(now) > kHoldSecs; });
}

LightningStatus LightningWatch::status(const QDateTime& now) const {
    LightningStatus st;
    if (sat_.isEmpty()) return st;

    // The nearest strike of the last ten minutes; once those are over, of the
    // last ten minutes that had any, until the all-clear.
    QDateTime newest;
    for (const Strike& s : strikes_)
        if (s.km <= kNearKm && s.when.secsTo(now) <= kHoldSecs
            && (!newest.isValid() || s.when > newest)) newest = s.when;
    if (newest.isValid()) {
        const QDateTime end = newest.secsTo(now) > kRecentSecs ? newest : now;
        const Strike* best = nullptr;
        for (const Strike& s : strikes_) {
            const qint64 age = s.when.secsTo(end);
            if (age <= kRecentSecs && s.km <= kNearKm && (!best || s.km < best->km)) best = &s;
        }
        st.level = best->km <= kCloseKm ? LightningStatus::Close : LightningStatus::Near;
        st.km = best->km;
        st.bearingDeg = qRound(bearing::initialDeg(lat_, lon_, best->lat, best->lon)) % 360;
        st.when = newest.secsTo(now) > kRecentSecs ? newest : best->when;
        return st;
    }
    const QDateTime since = lastData_.isValid() ? lastData_ : started_;
    st.level = since.secsTo(now) > kStaleSecs ? LightningStatus::NoData : LightningStatus::Clear;
    return st;
}

QDateTime LightningWatch::keyTime(const QString& key) {
    static const QRegularExpression re("_s(\\d{4})(\\d{3})(\\d{2})(\\d{2})(\\d{2})");
    const auto m = re.match(key);
    if (!m.hasMatch()) return {};
    const QDate day = QDate(m.captured(1).toInt(), 1, 1).addDays(m.captured(2).toInt() - 1);
    return QDateTime(day, QTime(m.captured(3).toInt(), m.captured(4).toInt(),
                                m.captured(5).toInt()), QTimeZone::utc());
}

bool LightningWatch::readStrikes(const QByteArray& data, QVector<QPointF>& points) {
    points.clear();
#ifdef HAVE_HDF5
    if (data.isEmpty()) return false;
    H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr);          // no stack dumps on a bad file
    const hid_t access = H5Pcreate(H5P_FILE_ACCESS);
    H5Pset_fapl_core(access, 1 << 16, false);             // in memory, nothing on disk
    H5Pset_file_image(access, const_cast<char*>(data.constData()), data.size());
    const hid_t file = H5Fopen("glm", H5F_ACC_RDONLY, access);
    H5Pclose(access);
    if (file < 0) return false;
    // Groups, not flashes: a flash's center can sit 50 miles from its near edge.
    QVector<float> lat, lon;
    const bool ok = readFloats(file, "group_lat", lat) && readFloats(file, "group_lon", lon)
                    && lat.size() == lon.size();
    H5Fclose(file);
    if (!ok) return false;
    points.reserve(lat.size());
    for (qsizetype i = 0; i < lat.size(); ++i)
        if (std::abs(lat[i]) <= 90 && std::abs(lon[i]) <= 180) points.append({lon[i], lat[i]});
    return true;
#else
    Q_UNUSED(data);
    return false;
#endif
}

} // namespace ttc
