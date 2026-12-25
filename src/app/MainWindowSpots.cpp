// SPDX-License-Identifier: GPL-2.0-or-later
// Spots: the SPOTS menu, every spot source, the labels they become, the
// station log behind their colors, and FreeDV reporting.
#include "ui/Theme.h"
#include "app/MainWindow.h"
#include "audio/LiveVoice.h"
#include "ui/SdrRxDialog.h"
#include "ui/FreeDvWindow.h"
#include "ui/TuneDialogs.h"
#ifdef HAVE_WDSP
#include "sdr/SdrRx.h"
#endif
#include "app/Bands.h"
#include "app/MainWindowInternal.h"
#include "contest/ContestDeck.h"
#include "contest/ContestEngine.h"
#include <numeric>
#include "log/CqrlogSync.h"
#include "log/LogDb.h"
#include "log/QrzLookup.h"
#include "log/QslUploader.h"
#include "log/WsjtxListener.h"
#include "ui/LogWindow.h"
#include "ui/SpotTableWindow.h"
#include "util/Keys.h"
#include "util/SpotMode.h"

#include <QSettings>
#include <QSlider>
#include <QStatusBar>
#include <QLabel>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QWidget>
#include <QtGlobal>
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QChronoTimer>
#endif
#include <QTimer>
#include <QToolButton>
#include <QMenu>
#include <QActionGroup>
#include <QWidgetAction>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QApplication>
#include <QHostAddress>
#include <QPushButton>
#include <QInputDialog>
#include <climits>
#include <QLineEdit>
#include <QSet>
#include <QShortcut>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QAbstractSpinBox>
#include <QSpinBox>
#include <QStandardPaths>
#include <QUdpSocket>
#include <QFile>
#include <QThread>
#include <cstring>
#include "app/ClassicLayout.h"
#include "app/PanelLayout.h"
#include "ui/MeterHost.h"
#include "ui/DisplayPanel.h"
#include "ui/SdrGainPanel.h"
#include "contest/QtcDialog.h"
#include "ui/SetupDialog.h"
#include "radio/PmMeter.h"
#include "cw/CwDecoder.h"
#include "cw/SkimmerEngine.h"
#include "cw/SkimServer.h"
#include "cw/SkimStft.h"
#include "rtty/RttySkimmer.h"
#include "ui/SkimViewWindow.h"
#include "net/FldigiClient.h"
#include "net/SpotClient.h"
#include "ui/DigiWindow.h"
#include "ui/SkimmerWindow.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace ttc {

// Spotter-area presets: ctys = CC Cluster spotter-origin country prefixes
// (SET/FILTER DOC/PASS list, coarse-but-practical major spotting countries
// per region); parks = POTA park country codes for the same region. Empty
// ctys = no filter. The Custom menu entry takes any DOC list verbatim.
struct SpotArea { const char* name; const char* ctys; const char* parks; };
static const SpotArea kSpotAreas[] = {
    {"All spotters",  "", ""},
    {"North America", "K,VE,XE,KL,KP4,KP2,CM,C6,ZF,6Y,HI,TI,V3,HP,YS,HR,TG,YN",
                      "US,CA,MX"},
    {"Europe",        "G,GM,GW,GI,GD,GU,GJ,EI,F,DL,PA,ON,LX,HB,OE,I,EA,CT,OK,OM,"
                      "SP,HA,YO,LZ,SV,S5,9A,E7,YU,Z3,OH,SM,LA,OZ,ES,YL,LY,EW,UR,UA",
                      "GB,IE,FR,DE,NL,BE,LU,CH,AT,IT,ES,PT,CZ,SK,PL,HU,RO,BG,GR,"
                      "SI,HR,RS,FI,SE,NO,DK,EE,LV,LT,UA"},
    {"Asia",          "JA,HL,BY,BV,VR,VU,4X,UA9,UA0,HS,9V,9M2,DU,YB,A4,A6,A7,A9,"
                      "HZ,EP,TA",
                      "JP,KR,CN,TW,IN,IL,TH,SG,MY,PH,ID"},
    {"Oceania",       "VK,ZL,KH6,KH2,FK,3D2,P2",
                      "AU,NZ,FJ,PG"},
    {"South America", "PY,LU,CE,CX,HK,YV,OA,HC,ZP,P4,PJ2,PJ4,8R,9Y",
                      "BR,AR,CL,UY,CO,VE,PE,EC,PY"},
    {"Africa",        "ZS,5Z,SU,CN,EA8,V5,9J,7X,3B8,5R,TR,TU,6W,Z2,A2",
                      "ZA,KE,EG,MA,NA,ZM,MU,MG,SN,ZW,BW"},
};

void MainWindow::setupSpotsMenu(const QString& stationCall) {
    // "SPOTS" dropdown: DX-cluster callsign labels on the panadapter. The feed
    // is a plain cluster telnet login (default VE7CC); host/port/login live in
    // QSettings (spots/host, spots/port, spots/login) for other nodes or RBN.
    auto* spotsBtn = new QToolButton(topStrip_);
    spotsBtn->setText("SPOTS ▾");
    spotsBtn->setPopupMode(QToolButton::InstantPopup);
    spotsBtn->setFocusPolicy(Qt::NoFocus);
    spotsBtn->setStyleSheet(
        QString(kSideBtnStyle));
    auto* spotsMenu = new QMenu(spotsBtn);
    styleMenu(spotsMenu);
    spotsOnAct_ = spotsMenu->addAction("Show spots");
    spotsOnAct_->setCheckable(true);
    lightWhile(spotsBtn, spotsMenu, [this] { return spotsOnAct_->isChecked(); });
    // Per-source toggles, so any mix works: just FT8 for a digital session,
    // just POTA for park hunting, everything for a contest.
    dxSpotsAct_ = spotsMenu->addAction("DX spots");
    dxSpotsAct_->setCheckable(true);
    dxSpotsAct_->setToolTip("Classic human cluster spots (yellow labels)");
    potaSpotsAct_ = spotsMenu->addAction("POTA spots");
    potaSpotsAct_->setCheckable(true);
    potaSpotsAct_->setToolTip("Park activations from api.pota.app (green labels "
                       "with the park reference)");
    ft8SpotsAct_ = spotsMenu->addAction("FT8 spots");
    ft8SpotsAct_->setCheckable(true);
    ft8SpotsAct_->setToolTip("FT8 skimmer spots from the cluster node (cyan labels, "
                      "placed at the station's actual offset in the watering hole)");
    wsjtSpotsAct_ = spotsMenu->addAction("My WSJT-X decodes");
    wsjtSpotsAct_->setCheckable(true);
    wsjtSpotsAct_->setChecked(QSettings().value(key::spotsWsjtx, true).toBool());
    wsjtSpotsAct_->setToolTip("Stations OUR WSJT-X decodes — CQs and anyone calling you (orange\n"
                       "ring) — at their place in the passband, colored by this logbook.\n"
                       "Clicking one shows it; it never retunes (the dial is WSJT-X's)");
    fdvSpotsAct_ = spotsMenu->addAction("FreeDV Reporter spots");
    fdvSpotsAct_->setCheckable(true);
    fdvSpotsAct_->setToolTip("Who is on FreeDV / RADE digital voice now, from qso.freedv.org\n"
                      "(orange labels; watch-only — nothing about this station is sent)");
    // RTTY spots (2026-11-07): a per-source switch like the rest, for the
    // band map what the table's RTTY chip is for the table — cluster spots
    // whose comment says RTTY (RBN's RTTY skimmers included) and the RTTY
    // deck's own decodes. DX off + RTTY on leaves RTTY alone on the map.
    rttySpotsAct_ = spotsMenu->addAction("RTTY spots");
    rttySpotsAct_->setCheckable(true);
    rttySpotsAct_->setToolTip("Cluster spots whose comment says RTTY (RBN's RTTY skimmers\n"
                       "included) and the RTTY deck's own decodes (salmon labels).\n"
                       "Turn the other sources off to see RTTY alone.");
    n1DupesAct_ = spotsMenu->addAction("Gray Not1MM contest dupes");
    n1DupesAct_->setCheckable(true);
    n1DupesAct_->setToolTip("While Not1MM runs, stations already worked in its current contest\n"
                        "draw gray on the band map, by that contest's own dupe rule\n"
                        "(read-only from Not1MM's log; nothing to set up in Not1MM)");
    // Spotter area: only show what's being heard in a chosen part of the
    // world (server-side CC Cluster spotter-origin filter); the same region
    // choice narrows POTA to that region's parks. Custom takes any CC
    // country-prefix list for slicing the world however the operator likes.
    auto* areaMenu = spotsMenu->addMenu("Spotter area");
    styleMenu(areaMenu);
    auto* areaGrp = new QActionGroup(spotsMenu);
    for (const SpotArea& a : kSpotAreas) {
        auto* act = areaMenu->addAction(a.name);
        act->setCheckable(true);
        act->setActionGroup(areaGrp);
        areaActs_.push_back(act);
    }
    areaCustomAct_ = areaMenu->addAction("Custom…");
    areaCustomAct_->setCheckable(true);
    areaCustomAct_->setActionGroup(areaGrp);
    spotsClearAct_ = spotsMenu->addAction("Clear spots");
    spotsMenu->addSeparator();
    // The whole feed as a sortable table (HRD-style needed-status columns).
    auto* tableAct = spotsMenu->addAction("Spot table…");
    tableAct->setToolTip("Every spot as a row: country/band/mode needed "
                         "columns,\nazimuth (click = rotate), double-click "
                         "= tune + log");
    connect(tableAct, &QAction::triggered, this,
            [this] { openSpotTable(); });
    spotsMenu->addSeparator();
    // DX watch: patterns matched against every spot; hits get an orange
    // alert ring, a status-bar callout and (optionally) a beep.
    watch_.setPatterns(QSettings().value(key::spotsWatch).toString());
    watchEditAct_ = spotsMenu->addAction(
        QString("Watch list… (%1)").arg(watch_.count()));
    watchEditAct_->setToolTip(
        "Alert patterns, one per line or space-separated:\n"
        "  W1AW      exact call\n"
        "  JA*       prefix\n"
        "  US-1234   POTA park\n"
        "  NEW       anything you never worked (red spots)\n"
        "Hits ring orange on the panadapter and call out in the status bar.");
    watchBeepAct_ = spotsMenu->addAction("Watch alert beep");
    watchBeepAct_->setCheckable(true);
    watchBeepAct_->setChecked(QSettings().value(key::spotsWatchBeep, true).toBool());
    connect(watchBeepAct_, &QAction::toggled, this, [](bool on) {
        QSettings().setValue(key::spotsWatchBeep, on);
    });
    spotsMenu->addSeparator();
    {   // Worked-before legend (colors fed from the cqrlog logbook).
        auto* legend = spotsMenu->addAction(
            "Call colors: red new · amber new band · green worked · gray "
            "cfmd  |  3 dots = country·band·mode");
        legend->setEnabled(false);
        legend->setToolTip(
            "Spot callsigns are colored from your cqrlog logbook:\n"
            "red = never worked, amber = worked but not on this band,\n"
            "green = worked this band, gray = confirmed (card/LoTW/eQSL).\n"
            "POTA spots color by the PARK (red = never hunted).\n"
            "A small edge bar keeps the source color (yellow DX / green "
            "POTA / cyan FT8 /\nviolet SKIM).\nPlain colors mean no logbook "
            "data yet — start cqrlog once to load it.");
    }
    spotsMenu->addSeparator();
    {
        // The cluster node is picked HERE (moved out of Setup 2026-10-28,
        // where it sat under RADIO and CW KEYER — "that silly place"):
        // a node that goes mute mid-session is rolled past from the same
        // menu that turns the spots on, and the pick applies at once.
        // The preset list is the nodes that answered a TCP probe from
        // this station (2026-09-21, re-probed 2026-10-28); CC Cluster
        // nodes honour SET/FT8 and the spotter-area filter, DXSpider
        // nodes ignore them.
        static const struct { const char* host; int port; const char* who; } kNodes[] = {
            {"w3lpl.net",            7373, "W3LPL — DXSpider, Maryland"},
            {"dxc.nc7j.com",         7373, "NC7J — CC Cluster"},
            {"dxc.k0xm.net",         7300, "K0XM — CC Cluster, Missouri"},
            {"k1ttt.net",            7373, "K1TTT — AR-Cluster"},
            {"dxc.ve7cc.net",          23, "VE7CC — CC Cluster, BC"},
            {"hamqth.com",           7300, "HamQTH — DXSpider, worldwide"},
            {"dxfun.com",            8000, "DXFun — DXSpider"},
            {"gb7djk.dxcluster.net", 7300, "GB7DJK — DXSpider, UK"},
        };
        QSettings s;
        const QString host  = s.value(key::spotsHost, "dxc.ve7cc.net").toString();
        const quint16 port  = static_cast<quint16>(s.value(key::spotsPort, 23).toUInt());
        const QString login = s.value(key::spotsLogin, stationCall).toString();
        spotSrcAct_ = spotsMenu->addAction(QString("source: %1:%2 as %3")
                                               .arg(host).arg(port).arg(login));
        spotSrcAct_->setEnabled(false);          // the readout, as it always was
        auto* nodeMenu = spotsMenu->addMenu("Change cluster node");   // right under it
        styleMenu(nodeMenu);
        auto* nodeGrp = new QActionGroup(nodeMenu);
        nodeGrp->setExclusive(true);
        QVector<QAction*> nodeActs;
        for (const auto& n : kNodes) {
            auto* act = nodeMenu->addAction(
                QString("%1:%2 — %3").arg(n.host).arg(n.port).arg(n.who));
            act->setCheckable(true);
            act->setActionGroup(nodeGrp);
            act->setData(QStringList{n.host, QString::number(n.port)});
            nodeActs.push_back(act);
            connect(act, &QAction::triggered, this, [this, act] {
                const QStringList d = act->data().toStringList();
                QSettings s;
                s.setValue(key::spotsHost, d.at(0));
                s.setValue(key::spotsPort, d.at(1).toInt());
                applyClusterSettings();
            });
        }
        auto* nodeOther = nodeMenu->addAction("Other node…");
        nodeOther->setCheckable(true);
        nodeOther->setActionGroup(nodeGrp);
        // Tick the saved node (a preset, or "Other" for a typed one).
        const auto tickNode = [nodeActs, nodeOther](const QString& h, int p) {
            for (QAction* a : nodeActs) {
                const QStringList d = a->data().toStringList();
                if (d.at(0) == h && d.at(1).toInt() == p) { a->setChecked(true); return; }
            }
            nodeOther->setChecked(true);
        };
        tickNode(host, port);
        connect(nodeOther, &QAction::triggered, this, [this, tickNode] {
            QSettings s;
            const QString cur = QString("%1:%2")
                .arg(s.value(key::spotsHost, "dxc.ve7cc.net").toString())
                .arg(s.value(key::spotsPort, 23).toInt());
            bool ok = false;
            const QString t = QInputDialog::getText(this, "Cluster node",
                "host:port (telnet DX cluster or RBN):", QLineEdit::Normal,
                cur, &ok).trimmed();
            const int colon = t.lastIndexOf(':');
            if (!ok || t.isEmpty()) {
                tickNode(s.value(key::spotsHost).toString(), s.value(key::spotsPort, 23).toInt());
                return;
            }
            const QString h = colon > 0 ? t.left(colon) : t;
            const int p = colon > 0 ? t.mid(colon + 1).toInt() : 7300;
            s.setValue(key::spotsHost, h);
            s.setValue(key::spotsPort, p > 0 ? p : 7300);
            tickNode(h, p > 0 ? p : 7300);
            applyClusterSettings();
        });
        nodeMenu->addSeparator();
        auto* loginAct = nodeMenu->addAction(QString("Login as %1…").arg(login));
        connect(loginAct, &QAction::triggered, this, [this, loginAct] {
            QSettings s;
            bool ok = false;
            const QString t = QInputDialog::getText(this, "Cluster login",
                "Callsign the node sees:", QLineEdit::Normal,
                s.value(key::spotsLogin, s.value(key::stationCallsign).toString()).toString(),
                &ok).trimmed().toUpper();
            if (!ok || t.isEmpty()) return;
            s.setValue(key::spotsLogin, t);
            loginAct->setText(QString("Login as %1…").arg(t));
            applyClusterSettings();
        });
        spotClient_.configure(host, port, login);
        spotsOnAct_->setChecked(s.value(key::spotsEnabled, true).toBool());
        dxSpotsAct_->setChecked(s.value(key::spotsDx, true).toBool());
        potaSpotsAct_->setChecked(s.value(key::spotsPota, true).toBool());
        ft8SpotsAct_->setChecked(s.value(key::spotsFt8, true).toBool());
        fdvSpotsAct_->setChecked(s.value(key::spotsFreedv, false).toBool());
        rttySpotsAct_->setChecked(s.value(key::spotsRtty, true).toBool());
        n1DupesAct_->setChecked(s.value(key::spotsNot1mmDupes, true).toBool());
    }
    spotsBtn->setMenu(spotsMenu);
    layout_->menuRow()->addSpacing(8);
    layout_->menuRow()->addWidget(spotsBtn);
}

void MainWindow::pushSpots() {
    // Cluster spots carry no location: place them by cty.dat prefix (country
    // center — good enough for a bearing), memoized per call so the FT8-rate
    // feed never rescans the prefix table.
    const auto ctyPlace = [this](SpotLabel& l) {
        auto it = ctyMemo_.constFind(l.call);
        if (it == ctyMemo_.constEnd()) {
            double la = 999.0, lo = 999.0;
            cty_.lookup(l.call, la, lo);
            it = ctyMemo_.insert(l.call, qMakePair(la, lo));
        }
        l.lat = it->first;
        l.lon = it->second;
    };
    // Worked-before status from the cqrlog logbook: POTA spots color by the
    // park (hunted or not — that's the POTA question), everything else by
    // call + band. No log data yet = '?' = plain kind colors.
    const auto logStatus = [this](const SpotLabel& l) -> char {
        if (!logbook_.ready()) return '?';
        if (l.kind == 'P')
            return logbook_.parkHunted(l.tag) ? 'W' : 'N';
        return logbook_.status(l.call, LogbookIndex::bandForHz(l.hz))
            .toLatin1();
    };
    // The dot triplet beside each label: is this spot's COUNTRY / this
    // band / this mode confirmed, worked, or needed (from the station
    // log — all '?' until it has data, and the dots stay invisible).
    const auto needFill = [this](SpotLabel& l) {
        const LogbookIndex::Need nd = logbook_.need(
            l.call, LogbookIndex::bandForHz(l.hz),
            guessSpotMode(l.kind, l.comment, l.hz));
        l.needC = nd.country.toLatin1();
        l.needB = nd.band.toLatin1();
        l.needM = nd.mode.toLatin1();
    };
    QVector<SpotLabel> labels;
    if (spotsOnAct_->isChecked()) {
        QSet<QString> seen;                    // POTA API entry wins (has
        if (potaSpotsAct_->isChecked())               // the park ref) over the
            for (const Spot& s : potaClient_.spots()) {  // cluster's copy
                // The spotter-area choice narrows POTA to that region's
                // parks (ref prefix, "US-2654" -> "US").
                if (!parkFilter_.isEmpty()
                    && !parkFilter_.contains(s.tag.section('-', 0, 0)))
                    continue;
                SpotLabel l{s.call, s.hz, s.atSecs, s.kind, s.tag,
                            s.lat, s.lon};
                l.status = logStatus(l);
                needFill(l);
                labels.push_back(l);
                seen.insert(s.call);
            }
        if (fdvSpotsAct_->isChecked())
            for (const Spot& s : freedv_.spots()) {
                SpotLabel l{s.call, s.hz, s.atSecs, s.kind, s.tag, s.lat, s.lon};
                ctyPlace(l);
                l.status = logStatus(l);
                l.spotter = s.spotter;
                l.comment = s.comment;
                l.mapHidden = s.mapHidden;
                needFill(l);
                labels.push_back(l);
            }
        for (const Spot& s : spotClient_.spots()) {
            // A spot that says RTTY answers to the RTTY switch, not
            // its source's (the table's chip rule, SpotTableWindow).
            if (guessSpotMode(s.kind, s.comment, s.hz) == QLatin1String("RTTY")) {
                if (!rttySpotsAct_->isChecked()) continue;
            } else {
                if (s.kind == 'D' && !dxSpotsAct_->isChecked()) continue;
                if (s.kind == 'F' && !ft8SpotsAct_->isChecked()) continue;
                if (s.kind == 'P' && !potaSpotsAct_->isChecked()) continue;
            }
            if (seen.contains(s.call)) continue;
            SpotLabel l{s.call, s.hz, s.atSecs, s.kind, s.tag, s.lat, s.lon};
            if (l.lat > 500.0) ctyPlace(l);
            l.status = logStatus(l);
            l.spotter = s.spotter;
            l.comment = s.comment;
            needFill(l);
            labels.push_back(l);
        }
    }
    // Skimmer finds ride along whenever the skimmer runs — they're this
    // station's own decodes, independent of the cluster feeds.
    if (skim_->enabled())
        for (const auto& s : skim_->spots()) {
            SpotLabel l{s.call, s.hz, s.atSecs, 'S',
                        s.wpm > 0 ? QString("%1w").arg(s.wpm) : QString()};
            ctyPlace(l);
            l.status = logStatus(l);
            needFill(l);
            labels.push_back(l);
        }
    // Our own RTTY decodes ('R'): calls heard in CQ / DE patterns on
    // the radio's audio, anchored at the dial, 15 minutes.
    if (!rttyHeard_.isEmpty() && rttySpotsAct_->isChecked()) {
        const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
        for (int i = rttyHeard_.size() - 1; i >= 0; --i)
            if (nowSecs - rttyHeard_[i].atSecs > 900) rttyHeard_.removeAt(i);
        for (const RttyHeard& h : rttyHeard_) {
            SpotLabel l{h.call, h.hz, h.atSecs, 'R', QStringLiteral("RTTY")};
            ctyPlace(l);
            l.status = logStatus(l);
            l.spotter = h.toMe ? QStringLiteral("calling you") : QStringLiteral("RTTY deck");
            l.comment = QStringLiteral("RTTY");
            l.alert = h.toMe;
            needFill(l);
            labels.push_back(l);
        }
    }
    // The RTTY skimmer's finds ('R' too, at the mark's RF). A call
    // the deck itself just printed is already on the map from above.
    if (rttySkim_->enabled() && rttySpotsAct_->isChecked())
        for (const auto& s : rttySkim_->spots()) {
            bool dup = false;
            for (const RttyHeard& h : rttyHeard_)
                if (h.call == s.call) dup = true;
            if (dup) continue;
            SpotLabel l{s.call, s.hz, s.atSecs, 'R', QStringLiteral("RTTY")};
            ctyPlace(l);
            l.status = logStatus(l);
            l.spotter = s.toMe ? QStringLiteral("calling you")
                               : QStringLiteral("RTTY skimmer");
            l.comment = QStringLiteral("RTTY");
            l.alert = s.toMe;
            needFill(l);
            labels.push_back(l);
        }
    // Our own WSJT-X decodes (CQs + calls to us), like the skimmer's
    // finds: this station's ears, independent of the cluster feeds.
    if (wsjtx_ && wsjtSpotsAct_->isChecked())
        for (const auto& h : wsjtx_->heard()) {
            SpotLabel l{h.call, h.hz, h.atSecs, 'J',
                        QString("%1dB").arg(h.snr)};
            ctyPlace(l);
            if (!h.grid.isEmpty()) {
                double la = 0, lo = 0;
                if (CtyLookup::gridToLatLon(h.grid, la, lo)) {
                    l.lat = la;
                    l.lon = lo;
                }
            }
            l.status = logStatus(l);
            l.spotter = h.toMe ? QStringLiteral("calling you")
                               : QStringLiteral("WSJT-X");
            l.comment = h.message;
            l.alert = h.toMe;          // orange ring: someone wants us
            needFill(l);
            labels.push_back(l);
        }
    // Parked calls — knob-QSY memories from the contest deck — ride
    // like local cluster spots and age out on a 20-minute clock.
    if (!parkedSpots_.isEmpty()) {
        const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
        for (int i = parkedSpots_.size() - 1; i >= 0; --i)
            if (nowSecs - parkedSpots_[i].atSecs > 1200)
                parkedSpots_.removeAt(i);
        for (const Spot& s : parkedSpots_) {
            SpotLabel l{s.call, s.hz, s.atSecs, 'D', QString(),
                        s.lat, s.lon};
            ctyPlace(l);
            l.status = logStatus(l);
            l.spotter = QStringLiteral("parked");
            l.comment = QStringLiteral("parked here");
            needFill(l);
            labels.push_back(l);
        }
    }
    // DX watch: flag hits, call out fresh ones (once per call per
    // half hour so a busy feed doesn't nag).
    if (!watch_.empty()) {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        for (SpotLabel& l : labels) {
            const bool hit = watch_.matches(
                l.call, l.kind == 'P' ? l.tag : QString(),
                QChar::fromLatin1(l.status));
            l.alert = l.alert || hit;  // a 'J' calling us keeps its ring
            if (!hit) continue;
            const qint64 last = watchNotified_.value(l.call, 0);
            if (now - last < 1800) continue;
            watchNotified_[l.call] = now;
            statusBar()->showMessage(
                QString("WATCH: %1 on %2 kHz")
                    .arg(l.call).arg(l.hz / 1000.0, 0, 'f', 1),
                10000);
            if (std::getenv("TTC_SELFTEST"))
                std::fprintf(stderr, "[watch] %s %.1f kHz\n",
                             qPrintable(l.call), l.hz / 1000.0);
            if (watchBeepAct_->isChecked()) QApplication::beep();
        }
    }
    // Contest mode: the map carries contest traffic ONLY. POTA and
    // FT8 spots sit out, and — N1MM's "Contest" mode filter, same
    // mechanism — every remaining spot's mode is judged (source
    // kind, then comment tags, then the band plan's phone edge) and
    // only the running contest's mode(s) pass. During a CW contest
    // the SSB-segment chatter vanishes, and what survives the fence
    // is, in practice, the contesters. What remains is colored by
    // what it is WORTH (mult / new / worked / zero) against THIS
    // contest's log alone. The SPOTS ▾ checkboxes come back
    // untouched when contest mode ends.
    if (contestDeck_ && contestDeckVisible()) {
        const QString cat = contestDeck_->contestModeCategory();
        labels.erase(
            std::remove_if(
                labels.begin(), labels.end(),
                [&cat](const SpotLabel& l) {
                    if (l.kind == 'P' || l.kind == 'F' || l.kind == 'V'
                        || l.kind == 'J')
                        return true;
                    const QString m =
                        guessSpotMode(l.kind, l.comment, l.hz);
                    if (cat == QLatin1String("MIXED"))
                        return m != QLatin1String("CW")
                            && m != QLatin1String("SSB");
                    return !cat.isEmpty() && m != cat;
                }),
            labels.end());
        // Busted-spot removal, N1MM's idea with a strict referee:
        // two calls one edit apart within 300 Hz are one station
        // skimmed twice; when master.scp vouches for exactly one,
        // the other is the busted copy. No referee, keep both.
        {
            QVector<int> idx(labels.size());
            std::iota(idx.begin(), idx.end(), 0);
            std::sort(idx.begin(), idx.end(),
                      [&labels](int a, int b) {
                          return labels[a].hz < labels[b].hz;
                      });
            QSet<int> drop;
            for (int a = 0; a + 1 < idx.size(); ++a)
                for (int b = a + 1;
                     b < idx.size()
                     && labels[idx[b]].hz - labels[idx[a]].hz <= 300;
                     ++b) {
                    const SpotLabel& A = labels[idx[a]];
                    const SpotLabel& B = labels[idx[b]];
                    if (!nearMissCall(A.call, B.call)) continue;
                    // Referees, in order: master.scp, then whether
                    // the call resolves to a COUNTRY at all —
                    // J12MED points nowhere, JI2MED points to
                    // Japan, and only one of them was ever real.
                    bool aOk = contestDeck_->scpHas(A.call);
                    bool bOk = contestDeck_->scpHas(B.call);
                    if (aOk == bOk) {
                        CtyInfo ci;
                        aOk = cty_.info(normalizeForCty(A.call), ci);
                        bOk = cty_.info(normalizeForCty(B.call), ci);
                    }
                    if (aOk == bOk) continue;
                    drop.insert(aOk ? idx[b] : idx[a]);
                }
            if (!drop.isEmpty()) {
                QList<int> dl = drop.values();
                std::sort(dl.begin(), dl.end(), std::greater<int>());
                for (int i : dl) labels.removeAt(i);
            }
        }
        for (SpotLabel& l : labels)
            l.contest = contestClassify(l.call, l.hz);
    } else if (not1mm_.active()) {
        // Not1MM's contest (the console's own deck is closed): its
        // dupes gray out, everything else keeps its usual colors.
        for (SpotLabel& l : labels)
            if (not1mm_.isDupe(l.call, l.hz, guessSpotMode(l.kind, l.comment, l.hz)))
                l.contest = 'W';
    }
    shownSpots_ = labels;
    pan_->setSpots(labels);
    if (spotTable_) spotTable_->setSpots(labels);
}

void MainWindow::setupSpotFeed() {
    pushSpots_ = [this] { pushSpots(); };            // contest toggle re-pushes for color
    connect(skim_, &SkimmerEngine::spotsChanged, this, &MainWindow::pushSpots);
    connect(watchEditAct_, &QAction::triggered, this,
            [this] {
                bool ok = false;
                const QString t = QInputDialog::getMultiLineText(
                    this, "DX watch list",
                    "Alert patterns — calls, prefixes (JA*), parks "
                    "(US-1234), NEW for\nnever-worked; one per line:",
                    watch_.patterns(), &ok);
                if (!ok) return;
                watch_.setPatterns(t);
                QSettings().setValue(key::spotsWatch, t);
                watchEditAct_->setText(
                    QString("Watch list… (%1)").arg(watch_.count()));
                watchNotified_.clear();
                pushSpots();
            });
    // The telnet feed runs while either skimmer does.
    const auto skimFeed = [this] {
        const bool want = skimEnable_->isChecked() || rttySkimEnable_->isChecked();
        if (want && !skimSrv_->active())
            skimSrv_->start(
                quint16(QSettings().value(key::skimTelnetPort, 7300).toUInt()));
        else if (!want && skimSrv_->active())
            skimSrv_->stop();
    };
    connect(skimEnable_, &QAction::toggled, this, [this, skimFeed](bool on) {
        QSettings().setValue(key::skimEnabled, on);
        applySkimGate();
        skimFeed();
        statusBar()->showMessage(on ? "CW skimmer ON (violet spots)"
                                    : "CW skimmer off", 5000);
        pushSpots();
    });
    connect(rttySkim_, &RttySkimmer::spotsChanged, this, &MainWindow::pushSpots);
    connect(rttySkimEnable_, &QAction::toggled, this, [this, skimFeed](bool on) {
        QSettings().setValue(key::skimRtty, on);
        rttySkim_->setEnabled(on);
        skimFeed();
        statusBar()->showMessage(on ? "RTTY skimmer ON (RTTY spots)"
                                    : "RTTY skimmer off", 5000);
        pushSpots();
    });
    skimFeed();
    // Recolor live when the logbook loads or a bridged QSO lands in it.
    connect(&logbook_, &LogbookIndex::updated, this, &MainWindow::pushSpots);
}

void MainWindow::setupLogSync() {
    // The console's own log (SQLite) is the second worked-before source —
    // and the only one for the country/band/mode needed-status dimensions.
    logDb_ = new LogDb(this);
    if (!logDb_->open())
        statusBar()->showMessage("station log: cannot open database", 6000);
    logbook_.attachCty(&cty_);
    logbook_.attachDb(logDb_);
    logbook_.start();
    // cqrlog -> console mirror: QSOs that land in cqrlog first (WSJT-X
    // digi, hand entries there) pull into this log too, so the needed-
    // dots agree across all modes. The other direction is the bridge.
    cqrSync_ = new CqrlogSync(logDb_, &cty_, this);
    connect(cqrSync_, &CqrlogSync::pulled, this, [this](int n) {
        statusBar()->showMessage(
            QString("station log: %1 QSO%2 mirrored from cqrlog")
                .arg(n).arg(n == 1 ? "" : "s"), 6000);
    });
    cqrSync_->start();
    // Online-log push (GridTracker-style instant uploads + retry sweep).
    // Successes stay quiet — the status columns are the record; failures
    // get one status-bar line so a dead service doesn't fail silently.
    uploader_ = new QslUploader(logDb_, this);
    // Every upload outcome shows in the status bar, success included —
    // the operator wants to SEE each QSO land (GridTracker's traffic
    // lines were the model).
    connect(uploader_, &QslUploader::serviceResult, this,
            [this](const QString& svc, bool ok, const QString& detail) {
                statusBar()->showMessage(svc + ": " + detail,
                                         ok ? 4000 : 8000);
            });
    // WSJT-X QSOs flow in over its UDP broadcast (GridTracker keeps doing
    // the online pushing for those unless log/wsjtxPush says otherwise).
    wsjtx_ = new WsjtxListener(logDb_, &cty_, this);
    wsjtx_->start();
    connect(wsjtx_, &WsjtxListener::heardChanged, this, [this] {
        if (pushSpots_) pushSpots_();
    });
    connect(wsjtx_, &WsjtxListener::stateChanged, this, &MainWindow::onWsjtxState);
    connect(wsjtx_, &WsjtxListener::qsoLogged, this,
            [this](qint64 id, const QString& call, bool pushWanted) {
                statusBar()->showMessage("logged " + call + " (WSJT-X)",
                                         4000);
                // live-found 2026-10-22: the New QSO window kept the call
                // after WSJT-X logged it.
                if (logWin_) logWin_->loggedElsewhere(call);
                if (pushWanted && uploader_) uploader_->pushQso(id);
                enrichQso(id, call);
            });
    // Clicking a decode (or starting a transmission) in WSJT-X rides the
    // same rails as a spot click: New QSO window pre-fills, cqrlog is
    // nudged, and the globe swings to the station.
    connect(wsjtx_, &WsjtxListener::dxChanged, this,
            [this](const QString& call, const QString& grid,
                   const QString& mode) {
                sendCqrLookup(call, {}, grid);
                if (logWin_ && logWin_->isVisible()) {
                    logWin_->setModeHint(mode);     // it points the rose too
                    return;
                }
                double lat = 0, lon = 0;
                if (CtyLookup::gridToLatLon(grid, lat, lon) || cty_.lookup(call, lat, lon))
                    rose_->pointAt(lat, lon, call);
            });
    qrz_ = new QrzLookup(this);
    // cqrlog's habit, kept: every logged QSO gets its callbook lookup and
    // the name/QTH/grid written into the log (only fields still empty).
    connect(qrz_, &QrzLookup::result, this,
            [this](const QString& call, bool ok, const QString& name,
                   const QString& qth, const QString& grid,
                   const QString&) {
                const auto ids = enrichPending_.values(call);
                enrichPending_.remove(call);
                if (!ok || !logDb_) return;
                for (const qint64 id : ids) {
                    Qso q = logDb_->qso(id);
                    if (q.id < 0) continue;
                    bool ch = false;
                    if (q.name.isEmpty() && !name.isEmpty()) {
                        q.name = name;
                        ch = true;
                    }
                    if (q.qth.isEmpty() && !qth.isEmpty()) {
                        q.qth = qth;
                        ch = true;
                    }
                    if (q.grid.isEmpty() && !grid.isEmpty()) {
                        q.grid = grid;
                        ch = true;
                    }
                    if (ch) logDb_->updateQso(q);
                }
            });
}

void MainWindow::setupSpotSources() {
    connect(&spotClient_, &SpotClient::spotsChanged, this, &MainWindow::pushSpots);
    connect(&spotClient_, &SpotClient::statusChanged, this,
            [this](const QString& s) { statusBar()->showMessage(s, 4000); });
    // Re-serve the whole aggregate on :7300 — cluster lines verbatim, POTA
    // formatted (the server throttles POTA's poll repetition) — so a
    // one-node client (HRD Logbook, cqrlog) points here and loses nothing
    // against a direct cluster connection, and gains the skimmer.
    connect(&spotClient_, &SpotClient::rawSpotLine,
            skimSrv_, &SkimServer::relayLine);
    connect(&potaClient_, &PotaClient::spotsChanged, this, [this] {
        for (const Spot& s : potaClient_.spots())
            skimSrv_->announcePota(s.call, s.hz, s.tag);
    });
    connect(&potaClient_, &PotaClient::spotsChanged, this, &MainWindow::pushSpots);
    connect(&potaClient_, &PotaClient::statusChanged, this,
            [this](const QString& s) { statusBar()->showMessage(s, 4000); });
    connect(spotsOnAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::spotsEnabled, on);
        spotClient_.setEnabled(on);
        potaClient_.setEnabled(on && potaSpotsAct_->isChecked());
        updateFreedvLink();
        pushSpots();
    });
    connect(potaSpotsAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::spotsPota, on);
        potaClient_.setEnabled(on && spotsOnAct_->isChecked());
        pushSpots();
    });
    connect(&not1mm_, &Not1mmLog::changed, this, [this] {
        const bool a = not1mm_.active();
        if (a != not1mmShownActive_) {
            not1mmShownActive_ = a;
            statusBar()->showMessage(a
                ? QString("Not1MM: %1, %2 QSOs — its dupes gray on the band map")
                      .arg(not1mm_.contestName()).arg(not1mm_.qsoCount())
                : QStringLiteral("Not1MM dupes: off"), 6000);
        }
        pushSpots();
    });
    connect(n1DupesAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::spotsNot1mmDupes, on);
        not1mm_.setEnabled(on);
    });
    not1mm_.setEnabled(n1DupesAct_->isChecked());
    connect(&freedv_, &FreeDvReporter::spotsChanged, this, &MainWindow::pushSpots);
    connect(&freedv_, &FreeDvReporter::qsyRequested, this,
            [this](const QString& from, qint64 hz, const QString& msg) {
        QApplication::beep();
        statusBar()->showMessage(QString("FreeDV: %1 asks you to QSY to %2 kHz%3 — double-click "
                                         "%1 in the FreeDV window to go")
                                     .arg(from).arg(hz / 1000.0, 0, 'f', 1)
                                     .arg(msg.isEmpty() ? QString() : " (\"" + msg + "\")"), 30000);
    });
    connect(&freedv_, &FreeDvReporter::statusChanged, this,
            [this](const QString& s) { statusBar()->showMessage(s, 4000); });
    connect(fdvSpotsAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::spotsFreedv, on);
        updateFreedvLink();
        pushSpots();
    });
    connect(wsjtSpotsAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::spotsWsjtx, on);
        pushSpots();
    });
    connect(ft8SpotsAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::spotsFt8, on);
        spotClient_.setFt8Wanted(on);              // reconfigures the node live
        pushSpots();
    });
    connect(dxSpotsAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::spotsDx, on);
        pushSpots();
    });
    connect(rttySpotsAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::spotsRtty, on);
        pushSpots();
    });
    // Spotter area: push the country list to the node (live if connected),
    // remember the park scope for POTA, and re-filter what's on screen.
    const auto applyArea = [this](const QString& ctys,
                                             const QString& parks,
                                             const QString& label) {
        spotClient_.setSpotterFilter(ctys);
        parkFilter_ = parks.isEmpty() ? QStringList()
                                      : parks.split(',', Qt::SkipEmptyParts);
        pushSpots();
        statusBar()->showMessage(ctys.isEmpty()
            ? QStringLiteral("spots: all spotters worldwide")
            : QString("spots: spotters filtered to %1").arg(label));
    };
    for (int i = 0; i < static_cast<int>(std::size(kSpotAreas)); ++i)
        connect(areaActs_[i], &QAction::triggered, this, [applyArea, i] {
            QSettings().setValue(key::spotsArea, kSpotAreas[i].name);
            applyArea(kSpotAreas[i].ctys, kSpotAreas[i].parks, kSpotAreas[i].name);
        });
    connect(areaCustomAct_, &QAction::triggered, this,
            [this, applyArea] {
        QSettings s;
        bool ok = false;
        const QString list = QInputDialog::getText(this,
            "Custom spotter filter",
            "Spotter country prefixes (CC Cluster list, e.g. K,VE,XE):",
            QLineEdit::Normal,
            s.value(key::spotsAreaCustomCty, "K,VE,XE").toString(), &ok)
            .trimmed().toUpper();
        if (!ok || list.isEmpty()) {               // canceled: restore the check
            const QString cur = s.value(key::spotsArea, "North America").toString();
            for (int i = 0; i < static_cast<int>(std::size(kSpotAreas)); ++i)
                if (cur == kSpotAreas[i].name) areaActs_[i]->setChecked(true);
            if (cur == "Custom") areaCustomAct_->setChecked(true);
            return;
        }
        s.setValue(key::spotsArea, "Custom");
        s.setValue(key::spotsAreaCustomCty, list);
        applyArea(list, QString(), "custom (" + list + ")");
    });
    connect(spotsClearAct_, &QAction::triggered, this, [this] { spotClient_.clear(); });
    {   // Restore the persisted area choice (default: North America).
        QSettings s;
        const QString cur = s.value(key::spotsArea, "North America").toString();
        bool found = false;
        for (int i = 0; i < static_cast<int>(std::size(kSpotAreas)); ++i)
            if (cur == kSpotAreas[i].name) {
                areaActs_[i]->setChecked(true);
                applyArea(kSpotAreas[i].ctys, kSpotAreas[i].parks,
                          kSpotAreas[i].name);
                found = true;
            }
        if (!found) {                              // stored custom list
            areaCustomAct_->setChecked(true);
            applyArea(s.value(key::spotsAreaCustomCty, "").toString(), QString(),
                      "custom");
        }
    }
    spotClient_.setFt8Wanted(ft8SpotsAct_->isChecked());  // before connect: config
    spotClient_.setEnabled(spotsOnAct_->isChecked());  // rides the login sequence
    potaClient_.setEnabled(spotsOnAct_->isChecked() && potaSpotsAct_->isChecked());
    updateFreedvLink();
}

void MainWindow::setupFreedvReporting() {
    // FreeDV reporting, freedv-gui's cadence: the dial and TX state as they
    // change, each end-of-over callsign at once (FreeDV Reporter + PSK
    // Reporter), and while in sync an empty-callsign rx_report every
    // second ("receiving something", freedv-gui's '--').
    auto* fdvTick = new QTimer(this);
    fdvTick->setInterval(250);
    connect(fdvTick, &QTimer::timeout, this, [this, seenCalls = 0, quietTicks = 0]() mutable {
        updateFreedvLink();
        // FreeDV follows the band's sideband as the dial moves (40 -> 20 m:
        // LSB -> USB); a flip by hand holds until the band changes.
        if (fdvMode_) {
            const Mode want = fdvSideband(centerHz_);
            static QString lastBand;
            const QString band = LogbookIndex::bandForHz(qint64(centerHz_));
            if (band != lastBand) {
                lastBand = band;
                if (want != fdvSb_) {
                    fdvSb_ = want;
                    applyMode(want);
                    panel_->clearModeSelection();
                }
            }
        }
#ifdef HAVE_WDSP
        if (fdvWin_ && sdrRx_) {
            const SdrRx::RadeStatus rs = sdrRx_->radeStatus();
            FreeDvWindow::Status st;
            st.sync = rs.sync;
            st.tx = radioTx_ && radeTxOn_;
            st.snrDb = rs.snrDb;
            st.freqOffsetHz = rs.freqOffsetHz;
            st.lastCall = QString::fromStdString(rs.lastCall);
            st.modemOutDb = live_ && live_->rade() ? live_->outputPeakDb() : -120.f;
            st.micDb = live_ && live_->rade() ? live_->inputPeakDb() : -120.f;
            fdvWin_->setStatus(st);
            fdvWin_->setStations(freedv_.stations(), qint64(centerHz_));
            if (rs.calls > seenCalls && !rs.lastCall.empty() && !isOwnCall(st.lastCall))
                fdvWin_->addHeard(st.lastCall, int(std::lround(rs.snrDb)), qint64(centerHz_));
        }
#endif
        if (!fdvReportingNow_) {
#ifdef HAVE_WDSP
            if (sdrRx_) seenCalls = sdrRx_->radeStatus().calls;
#endif
            return;
        }
        freedv_.reportFrequency(qint64(centerHz_));
        freedv_.reportTransmit(radeTxOn_ && radioTx_);
#ifdef HAVE_WDSP
        if (!sdrRx_) return;
        const SdrRx::RadeStatus r = sdrRx_->radeStatus();
        if (r.calls != seenCalls) {
            if (r.calls > seenCalls && !r.lastCall.empty()
                && !isOwnCall(QString::fromStdString(r.lastCall))) {
                const QString call = QString::fromStdString(r.lastCall);
                freedv_.reportHeard(call, int(std::lround(r.snrDb)));
                psk_.addHeard(call, qint64(centerHz_), int(std::lround(r.snrDb)));
                quietTicks = 0;
            }
            seenCalls = r.calls;
        }
        // Every second while in sync, as freedv-gui does: the Reporter
        // highlights a receiving station's row only for 5 s after its
        // last report (freedv_reporter.cpp RX_COLORING_SHORT_TIMEOUT_SEC)
        // — live-found at 10 s: W4NMH saw our "green bar" mostly dark.
        if (r.sync && !radioTx_ && ++quietTicks >= 4) {
            quietTicks = 0;
            freedv_.reportHeard(QString(), int(std::lround(r.snrDb)));
        }
#endif
    });
    fdvTick->start();
}

} // namespace ttc
