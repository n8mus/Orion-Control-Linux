// SPDX-License-Identifier: GPL-2.0-or-later
// The RSP2: the SDR menu, gain and antenna control, the TX monitor, and the IQ
// chain from USB callback to spectrum, skimmers and recorder.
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

#ifdef HAVE_SDRPLAY

void MainWindow::setupSdrMenu() {
    // "SDR" button: CLICK = SDR receive audio (WDSP) on/off, lit while it
    // plays; RIGHT-CLICK = the RSP2 hardware menu (antenna, gain, notch,
    // IQ recording, the audio window with its noise controls…). It was a
    // dropdown whose only off switch sat two levels down in that window —
    // the operator wanted the sound gone and couldn't find it (2026-10-27).
    // Antenna A = Orion spare jack, B = Omni VII spare jack — switch it when you
    // switch radios; it retunes the panadapter input live.
    sdrBtn_ = new QToolButton(topStrip_);
    sdrBtn_->setText("SDR ▾");
    sdrBtn_->setFocusPolicy(Qt::NoFocus);
    sdrBtn_->setToolTip("Click: SDR receive audio on/off (PC speakers / headset).\n"
                       "Right-click: RSP2 menu — antenna, gain, notch, recording, "
                       "audio window.");
    sdrBtn_->setStyleSheet(
        QString(kSideBtnStyle));
    sdrMenu_ = new QMenu(sdrBtn_);
    styleMenu(sdrMenu_);
    // Lit while the SDR receive audio (WDSP) plays.
    lightWhile(sdrBtn_, sdrMenu_, [this] { return sdrRx_ && sdrRx_->running(); });
    sdrBtn_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(sdrBtn_, &QToolButton::customContextMenuRequested, this,
            [this](const QPoint& p) { sdrMenu_->exec(sdrBtn_->mapToGlobal(p)); });
    connect(sdrBtn_, &QToolButton::clicked, this, [this] {
        if (!sdrRxUserSetOn_) {                 // built without WDSP: just the menu
            sdrMenu_->exec(sdrBtn_->mapToGlobal(QPoint(0, sdrBtn_->height())));
            return;
        }
        if (fdvMode_) {                         // FreeDV owns the SDR audio
            statusBar()->showMessage("FreeDV mode owns the SDR audio — leave FreeDV first", 5000);
            refreshLights();
            return;
        }
        const bool got = sdrRxUserSetOn_(!(sdrRx_ && sdrRx_->running()));
#ifdef HAVE_WDSP
        if (sdrRxDlg_) sdrRxDlg_->setOn(got);   // the dialog exists only with WDSP
#else
        (void)got;
#endif
        refreshLights();
    });
    sdrMenu_->setToolTipsVisible(true);   // hardware entries carry their limits
}

void MainWindow::setupRadioMenu() {
    // Radio picker: which driver the console runs. Takes effect on the next
    // launch (the driver, serial framing, and rigctld identity are built at
    // startup). TTC_RADIO env still overrides for testing.
    {
        auto* radioGroup = new QActionGroup(this);
        radioGroup->setExclusive(true);
        // Every way of reaching a radio is its own entry with its OWN saved
        // device profile — Orion serial (radio/deviceOrion), Omni VII serial
        // (radio/deviceSerial) and Omni VII Ethernet (radio/deviceRemote)
        // never stomp each other. Picking an entry writes model + connection
        // + that profile's device into radio/device and RESTARTS the console
        // (drivers are built at startup), so switching radios or Omni
        // serial<->remote is one click. Live-found: the old entries changed
        // only the model, leaving the previous radio's device behind — an
        // Orion pick after Omni-remote tried to open udp: and needed two
        // manual restart cycles to untangle.
        struct Ship {
            const char* label; const char* model; const char* conn;
            const char* devKey; const char* devDefault;
        };
        // devDefault is empty on purpose: an unconfigured radio must send the
        // operator to Station setup (which lists this machine's real ports)
        // rather than to a device path that exists on one developer's bench.
        static constexpr Ship kFleet[] = {
            {"Radio: USS Orion  (565)",    "orion",  nullptr,
             key::radioDeviceOrion, ""},
            {"Radio: USS Orion II  (566)", "orion2", nullptr,
             key::radioDeviceOrion, ""},
            {"Radio: USS Omni VII  588 — front panel (serial)", "omni8",
             "serial", key::radioDeviceSerial, ""},
            {"Radio: USS Omni VII  588 — remote (Ethernet)",    "omni8",
             "remote", key::radioDeviceRemote, ""},
        };
        const QString current = radioModelChoice();
        const QString curConn =
            QSettings().value(key::radioConnection, "serial").toString();
        for (const Ship& ship : kFleet) {
            auto* act = radioGroup->addAction(sdrMenu_->addAction(ship.label));
            act->setCheckable(true);
            const bool modelMatch =
                current == ship.model
                || (current == "omni7" && QString(ship.model) == "omni8");
            const bool connMatch = !ship.conn || curConn == ship.conn;
            if (modelMatch && connMatch) act->setChecked(true);
            connect(act, &QAction::triggered, this, [this, ship] {
                QSettings s;
                // Seed a missing Orion profile from the device that's live
                // right now if it's already a serial path (migration: Jon's
                // Orion answers on /dev/ttyS0, not the /dev/orion default).
                QString dev = s.value(ship.devKey).toString();
                if (dev.isEmpty()) {
                    const QString cur = s.value(key::radioDevice).toString();
                    const bool serialish = !cur.startsWith("udp:") && !cur.isEmpty();
                    dev = (!ship.conn && serialish) ? cur
                                                    : QString(ship.devDefault);
                    s.setValue(ship.devKey, dev);
                }
                if (dev.trimmed().isEmpty()) {
                    // Nothing saved for that radio yet: restarting now would
                    // come up radio-less with no word why. Ask for it.
                    s.setValue(key::radioModel, ship.model);
                    if (ship.conn) s.setValue(key::radioConnection, ship.conn);
                    statusBar()->showMessage(
                        "That radio has no port or address set yet: enter it in "
                        "Station setup, then Save", 15000);
                    openSetup();
                    return;
                }
                s.setValue(key::radioModel, ship.model);
                if (ship.conn) s.setValue(key::radioConnection, ship.conn);
                s.setValue(key::radioDevice, dev);
                s.sync();
                statusBar()->showMessage(
                    QString("radio: %1 — restarting…")
                        .arg(QString(ship.label).mid(7)));
                QTimer::singleShot(300, this, [] {
                    QStringList args = qApp->arguments().mid(1);
                    if (!args.contains("--wait-lock")) args << "--wait-lock";
                    QProcess::startDetached(qApp->applicationFilePath(), args);
                    qApp->quit();
                });
            });
        }
        // TX audio source for remote transmit (TRIP): what the radio sends
        // when the console keys it over Ethernet. Read live on each key.
        auto* txMenu = sdrMenu_->addMenu("TX audio (remote)");
        auto* txGroup = new QActionGroup(this);
        txGroup->setExclusive(true);
        enum { TxRadio, TxMic, TxDigital };
        const auto txNow = [this] {
            return liveNet_ ? TxMic
                   : QSettings().value(key::radioTripAudio, false).toBool() ? TxDigital : TxRadio;
        };
        const std::pair<const char*, int> kTxSrc[] = {
            {"The radio's own inputs  (front mic, SignaLink)", TxRadio},
            {"Computer mic  (same as LIVE)", TxMic},
            {"Digital  (fldigi over the network)", TxDigital}};
        for (const auto& [label, what] : kTxSrc) {
            auto* act = txGroup->addAction(txMenu->addAction(label));
            act->setCheckable(true);
            connect(txMenu, &QMenu::aboutToShow, act,
                    [act, txNow, w = what] { act->setChecked(txNow() == w); });
            connect(act, &QAction::triggered, this, [this, w = what] {
                if (w == TxMic) { userLive(true); return; }
                if (liveMic_ || QSettings().value(key::radioLiveNet, false).toBool())
                    userLive(false);
                setTripAudio(w == TxDigital,
                             QSettings().value(key::radioTripSourceDigital).toString());
                statusBar()->showMessage(
                    w == TxDigital ? "TX audio: digital, from the next key"
                                   : "TX audio: the radio's own inputs, from the next key", 6000);
            });
        }
        txMenu->addSeparator();
        auto* digAct = txMenu->addAction("Remote FT8  (WSJT-X over the network, no SignaLink)");
        digAct->setCheckable(true);
        digAct->setChecked(!QSettings().value(key::radioRipDigitalSink).toString().isEmpty());
        connect(digAct, &QAction::triggered, this, [this, digAct](bool on) {
            if (!setRemoteDigital(on)) digAct->setChecked(false);
        });
        {   // receive level into that WSJT-X (aim for 30-60 dB on its meter)
            auto* w = new QWidget(txMenu);
            auto* lay = new QHBoxLayout(w);
            lay->setContentsMargins(10, 4, 10, 4);
            auto* lbl = new QLabel("WSJT-X RX level", w);
            auto* sl = new QSlider(Qt::Horizontal, w);
            auto* val = new QLabel(w);
            lbl->setStyleSheet("color: " CLR_TEXT "; font-size: 12px;");
            val->setStyleSheet("color: " CLR_HANDLE "; font-size: 12px; font-weight: bold;");
            val->setFixedWidth(56);
            sl->setRange(-50, 0);
            sl->setFixedWidth(150);
            digDb_ = std::clamp(QSettings().value(key::radioRipDigitalDb, -30).toInt(), -50, 0);
            sl->setValue(digDb_);
            val->setText(QString("%1 dB").arg(digDb_));
            lay->addWidget(lbl);
            lay->addWidget(sl);
            lay->addWidget(val);
            connect(sl, &QSlider::valueChanged, this, [this, val](int v) {
                digDb_ = v;
                val->setText(QString("%1 dB").arg(v));
                QSettings().setValue(key::radioRipDigitalDb, v);
            });
            auto* act = new QWidgetAction(txMenu);
            act->setDefaultWidget(w);
            txMenu->addAction(act);
        }
        // TX audio shaping — Omni VII REMOTE-only DSP the front panel can't
        // reach while remote (and the Orion doesn't have at all): the *C1I
        // TX equalizer tilt (-20 dB "high pitched" .. 0 flat .. +20 dB
        // "very bassy", 1 dB steps) and the *C1J low-end rolloff corner
        // (70-300 Hz — where the SSB low end starts attenuating; lower =
        // more bass gets through). Persisted and re-applied at connect (only
        // once the operator has touched them, so an untouched radio keeps
        // its own menu settings). Sliders live in the menu via
        // QWidgetAction, so the TX bar's minimum width is untouched.
        {
            QSettings s;
            const QString mdl = radioModelChoice();
            const bool omniRemote =
                (mdl == "omni8" || mdl == "omni7")
                && s.value(key::radioDevice).toString().startsWith("udp:");
            auto* shapeMenu = sdrMenu_->addMenu("TX audio shaping (bass/EQ)");
            shapeMenu->setEnabled(omniRemote);
            if (!omniRemote)
                shapeMenu->setToolTip("Omni VII over Ethernet only — the "
                                      "*C1 DSP group answers in REMOTE mode");
            auto addShapeSlider = [&](const QString& name, int min, int max,
                                      int step, const QString& key, int def,
                                      const QString& suffix, auto sendFn) {
                auto* w = new QWidget(shapeMenu);
                auto* lay = new QHBoxLayout(w);
                lay->setContentsMargins(10, 4, 10, 4);
                auto* lbl = new QLabel(name, w);
                lbl->setStyleSheet("color: " CLR_TEXT "; font-size: 12px;");
                lbl->setFixedWidth(64);
                auto* sl = new QSlider(Qt::Horizontal, w);
                sl->setRange(min, max);
                sl->setSingleStep(step);
                sl->setFixedWidth(150);
                auto* val = new QLabel(w);
                val->setStyleSheet(
                    "color: " CLR_HANDLE "; font-size: 12px; font-weight: bold;");
                val->setFixedWidth(56);
                const int cur = QSettings().value(key, def).toInt();
                sl->setValue(cur);
                val->setText(QString::number(cur) + suffix);
                lay->addWidget(lbl);
                lay->addWidget(sl);
                lay->addWidget(val);
                connect(sl, &QSlider::valueChanged, this,
                        [this, val, suffix, key, sendFn](int v) {
                            val->setText(QString::number(v) + suffix);
                            QSettings().setValue(key, v);
                            sendFn(v);
                        });
                auto* act = new QWidgetAction(shapeMenu);
                act->setDefaultWidget(w);
                shapeMenu->addAction(act);
            };
            addShapeSlider("TX EQ", -20, 20, 1, key::txEqDb, 0, " dB",
                           [this](int v) {
                               radio_->setTxEq(v);
                               statusBar()->showMessage(
                                   QString("TX EQ %1 dB (+ = bassy)").arg(v));
                           });
            addShapeSlider("Rolloff", 70, 300, 10, key::txRolloffHz, 70, " Hz",
                           [this](int v) {
                               radio_->setTxRolloff(v);
                               statusBar()->showMessage(
                                   QString("TX low-end rolloff %1 Hz "
                                           "(lower = more bass)").arg(v));
                           });
        }
        auto* setupAct = sdrMenu_->addAction("Station setup…");
        connect(setupAct, &QAction::triggered, this, &MainWindow::openSetup);
        sdrMenu_->addSeparator();
    }
}

void MainWindow::setupSdrInputs() {
    auto* antGroup = new QActionGroup(this);
    antGroup->setExclusive(true);
    antAAct_ = antGroup->addAction(sdrMenu_->addAction("Antenna A  (Orion)"));
    antBAct_ = antGroup->addAction(sdrMenu_->addAction("Antenna B  (Omni VII)"));
    antAAct_->setCheckable(true);
    antBAct_->setCheckable(true);
    sdrMenu_->addSeparator();
    bcNotchAct_ = sdrMenu_->addAction("Broadcast (MW) notch");
    bcNotchAct_->setCheckable(true);
    bcNotchAct_->setToolTip(
        "RSP2 hardware band-stop across the AM broadcast band, ahead of\n"
        "the tuner. On the higher bands it changes no real signal — what\n"
        "it removes there is the junk strong AM stations make inside the\n"
        "RSP2 when the front end is driven hard.\n"
        "\n"
        "ONLY WORKS AT LNA 0-2. Measured on this receiver at 80 m, mean\n"
        "change over the ten strongest signals in the window:\n"
        "    LNA 0  -10 dB      LNA 3  -1 dB\n"
        "    LNA 1  -31 dB      LNA 5   0 dB\n"
        "    LNA 2  -11 dB      LNA 7   0 dB\n"
        "Above state 2 the RSP2 does not switch the filter in at all, no\n"
        "matter who asks. To use the notch, drop the LNA to 0-2 and take\n"
        "the level back with IF gain reduction — or just use Notch mode\n"
        "below, which parks the gain there for you.");
    notchModeAct_ = sdrMenu_->addAction("Notch mode  (LNA 1 / IF -59 dB)");
    notchModeAct_->setCheckable(true);
    notchModeAct_->setToolTip(
        "Switches the broadcast notch in AND parks the gain at the only\n"
        "setting where the RSP2 actually puts it in circuit: LNA 1 with\n"
        "the IF gain reduction at maximum. Measured on 80 m, this takes\n"
        "24 dB off the broadcast ghosts; LNA 7 takes off nothing, and a\n"
        "low LNA with light IF reduction just saturates the front end.\n"
        "\n"
        "Switching it off hands your own gain back. Moving the IF or LNA\n"
        "control by hand drops out of notch mode, like Auto LNA does.");
    sdrMenu_->addSeparator();
}

void MainWindow::setupIqRecorder() {
    // Band recorder: raw capture to disk so the whole pipeline (skimmer
    // included) can be re-run on a real recording. Park on the band first
    // — the recording stops itself if the dial moves.
    iqRec_ = new IqRecorder(this);
    recIqAct_ = sdrMenu_->addAction("Record band IQ (~4 MB/s)");
    recIqAct_->setCheckable(true);
    recIqAct_->setToolTip(
        "Write the raw 1 MHz capture to disk (.tciq). Everything the "
        "panadapter\nsees, replayable through the skimmer/decoder later. "
        "Park on the band first;\ntuning stops the recording.");
    connect(recIqAct_, &QAction::toggled, this, [this](bool on) {
        if (on) {
            const QString path = IqRecorder::defaultDir()
                + QString("/%1-%2kHz.tciq")
                      .arg(QDateTime::currentDateTimeUtc()
                               .toString("yyyyMMdd-hhmmss"))
                      .arg(centerHz_ / 1000);
            // Header rate must be the rate feed() actually receives — it
            // was left at the old 500 k literal when the capture went to
            // 1 MHz (found 2026-08-06 before any capture was taken wrong).
            // The dial rides in the v2 header because center − dial is
            // whatever the LO policy made it (band frames park the LO
            // above the frame, CTUN parks it anywhere).
            if (iqRec_->start(path,
                              sdrSpanHz_ > 0 ? double(sdrSpanHz_)
                                             : double(kSdrCaptureHz),
                              double(centerHz_) + loOffHz_,
                              double(centerHz_)))
                statusBar()->showMessage("IQ recording -> " + path);
            else {
                statusBar()->showMessage("IQ record: cannot open " + path,
                                         6000);
                const QSignalBlocker b(recIqAct_);
                recIqAct_->setChecked(false);
            }
        } else if (iqRec_->active()) {
            iqRec_->stop();
            statusBar()->showMessage(
                QString("IQ recording saved (%1 MB): %2")
                    .arg(iqRec_->bytesWritten() / 1048576)
                    .arg(iqRec_->path()), 10000);
        }
    });
    connect(iqRec_, &IqRecorder::progress, this,
            [this](qint64 bytes, double secs) {
                static int n = 0;
                if (++n % 25 == 0)         // every ~5 s, not every drain
                    statusBar()->showMessage(
                        QString("IQ recording  %1 s   %2 MB")
                            .arg(int(secs)).arg(bytes / 1048576));
            });
    // Timed unattended capture (RX only): tune + record at a UTC time.
    schedIqAct_ = sdrMenu_->addAction("Schedule IQ recording…");
    schedIqAct_->setToolTip(
        "Arm a one-shot recording: at the set UTC time the console tunes\n"
        "to the chosen dial and records band IQ for the duration (W1AW\n"
        "code practice, overnight opening studies). Select again to cancel.");
    connect(schedIqAct_, &QAction::triggered, this,
            &MainWindow::scheduleIqRecordingDialog);
    sdrMenu_->addSeparator();
}

void MainWindow::setupSdrGain() {
    // Front-end gain, live-adjustable: too much gain = ADC overload warnings
    // and a taller DC spike; too little buries weak signals. IF slider shows
    // gain (right = hotter, mapped to the API's 59..20 dB reduction); LNA is
    // the coarse attenuator (0 = max gain .. 8 = max attenuation).
    auto* gainW = new SdrGainPanel(sdrMenu_);       // ui/SdrGainPanel
    ifGainSl_ = gainW->ifGain();
    ifGainVal_ = gainW->ifValue();
    lnaBox_ = gainW->lna();
    autoLnaBox_ = gainW->autoLna();
    auto* gainAction = new QWidgetAction(sdrMenu_);
    gainAction->setDefaultWidget(gainW);
    sdrMenu_->addAction(gainAction);

    sdrBtn_->setMenu(sdrMenu_);
    setupSdrRxUi(sdrMenu_);                       // Receive audio (WDSP) submenu
    layout_->menuRow()->addSpacing(8);
    layout_->menuRow()->addWidget(sdrBtn_);

    {   // restore persisted RSP2 state before start() applies it
        QSettings s;
        const bool useB  = s.value(key::sdrAntennaB, false).toBool();
        const bool nMode = s.value(key::sdrNotchMode, false).toBool();
        const bool bcn   = nMode || s.value(key::sdrBroadcastNotch, false).toBool();
        // Notch mode owns the gain while it is on, but sdr/gRdB and sdr/lna
        // keep holding the OPERATOR's gain the whole time — that is what
        // switching notch mode off hands back, so it must never be written
        // over with the parked values.
        const int  gr = nMode ? SdrPlaySource::kNotchModeGRdB
                              : std::clamp(s.value(key::sdrGRdB, 40).toInt(), 20, 59);
        const int  ls = nMode ? SdrPlaySource::kNotchModeLna
                              : std::clamp(s.value(key::sdrLna, 6).toInt(), 0, 8);
        (useB ? antBAct_ : antAAct_)->setChecked(true);
        bcNotchAct_->setChecked(bcn);
        notchModeAct_->setChecked(nMode);
        sdr_.setAntennaB(useB);
        sdr_.setBroadcastNotch(bcn);
        sdr_.setGain(gr, ls);
        const QSignalBlocker b1(ifGainSl_), b2(lnaBox_);
        ifGainSl_->setValue(gr);
        lnaBox_->setCurrentIndex(ls);
        ifGainVal_->setText(QString("-%1 dB").arg(gr));
    }
    auto applySdrGain = [this] {
        const int gr = ifGainSl_->value(), ls = lnaBox_->currentIndex();
        ifGainVal_->setText(QString("-%1 dB").arg(gr));
        sdr_.setGainLive(gr, ls);
        QSettings s;
        s.setValue(key::sdrGRdB, gr);
        s.setValue(key::sdrLna, ls);
        // Hand-set gain wins over notch mode, exactly as it does over Auto
        // LNA. Notch mode's own gain moves come through with the widgets
        // blocked, so they never land here.
        if (notchModeAct_->isChecked()) {
            const QSignalBlocker b(notchModeAct_);
            notchModeAct_->setChecked(false);
            s.setValue(key::sdrNotchMode, false);
        }
        // Raising the LNA past state 2 takes the broadcast notch out of
        // circuit (see SdrPlaySource::kNotchDeadAboveLna) — silently, in the
        // hardware. If the operator is relying on the notch, say so here
        // rather than let him hunt the ghosts it stops removing.
        const bool notchInert =
            sdr_.broadcastNotch() && !sdr_.notchCanWork();
        statusBar()->showMessage(
            QString("SDR gain: IF -%1 dB  LNA state %2%3").arg(gr).arg(ls)
                .arg(notchInert ? "  —  broadcast notch is INERT above LNA 2"
                                : ""),
            notchInert ? 10000 : 0);
    };
    connect(ifGainSl_, &QSlider::valueChanged, this, applySdrGain);
    connect(lnaBox_, &QComboBox::currentIndexChanged, this, applySdrGain);
    // --- Auto LNA wiring ---
    autoLnaBox_->setChecked(QSettings().value(key::sdrAutoLna, true).toBool());
    // Release floor: quiet must not invite the shack's RFI up out of the
    // noise (40 m grew spikes at LNA 1 the one evening this defaulted to
    // 0 — see AutoGain.h). Per-station RF fact, so a setting.
    autoLna_.setMinLna(QSettings().value("sdr/minLna", 3).toInt());
    autoLna_.reset(lnaBox_->currentIndex(), QDateTime::currentMSecsSinceEpoch());
    connect(autoLnaBox_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(key::sdrAutoLna, on);
        if (on)
            autoLna_.reset(lnaBox_->currentIndex(),
                           QDateTime::currentMSecsSinceEpoch());
        statusBar()->showMessage(on ? "Auto LNA ON" : "Auto LNA off (manual)",
                                 4000);
    });
    connect(lnaBox_, &QComboBox::currentIndexChanged, this,
            [this](int) {
                // The operator's hand wins: a manual LNA change takes the
                // loop out (re-check the box to hand it back).
                if (autoLnaBox_->isChecked()) {
                    const QSignalBlocker b(autoLnaBox_);
                    autoLnaBox_->setChecked(false);
                    QSettings().setValue(key::sdrAutoLna, false);
                    statusBar()->showMessage(
                        "Auto LNA off — manual control", 5000);
                }
            });
    auto* agcTick = new QTimer(this);
    agcTick->setInterval(1000);
    connect(agcTick, &QTimer::timeout, this,
            [this] {
                const float pk = iqPeak_.exchange(0.0f);
                if (pk <= 0.0f || replayThread_) return;   // no live stream
                if (txMonOn_ || radioTx_) return;  // TX peaks aren't band state
                // Panic-slammed samples make the band look QUIET — feeding
                // them to the release logic ratcheted the LNA to 0 today
                // (live-found: spur forest + persisted sdr/lna=0). Sit the
                // window out entirely.
                if (panicked_) return;
                if (!autoLnaBox_->isChecked()) return;
                const double dbfs = 20.0 * std::log10(double(pk));
                const auto d = autoLna_.tick(
                    dbfs, QDateTime::currentMSecsSinceEpoch());
                if (!d.step) return;
                sdr_.setGainLive(ifGainSl_->value(), d.lna);
                QSettings().setValue(key::sdrLna, d.lna);
                {
                    const QSignalBlocker b(lnaBox_);   // don't trip manual-off
                    lnaBox_->setCurrentIndex(d.lna);
                }
                statusBar()->showMessage(
                    QString("auto LNA -> %1  (%2, peaks %3 dBFS)")
                        .arg(d.lna).arg(d.why).arg(dbfs, 0, 'f', 1), 6000);
            });
    agcTick->start();
}

void MainWindow::setupTxMonitor() {
    // TX monitor (Option A): while transmitting, slam the RSP2 to maximum
    // attenuation so the panadapter shows the operator's own signal at the
    // "0.9 W look" instead of ADC-clipped garbage — the tap runs ~20-25 dB
    // past clipping at 100 W. Triggers, OR'd: the radio's TX-format meter
    // reply (paddle/mic PTT, ~a poll cycle), console-keyed PTT (manual
    // tune, DVR — instant), and a BURST of ADC overload events within one
    // 100 ms tick (milliseconds; a burst is required so a single RX
    // overload from a broadcaster stays Auto LNA's business). A 1 s hang
    // keeps the gain from flapping between CW elements and SSB syllables.
    txMonAct_ = sdrMenu_->addAction("TX monitor (gain drop on transmit)");
    txMonAct_->setCheckable(true);
    txMonAct_->setChecked(QSettings().value(key::sdrTxMon, true).toBool());
    txMonAct_->setToolTip(
        "While transmitting, drop the RSP2 gain hard so your own signal\n"
        "shows cleanly on the panadapter (keying envelope, speech width)\n"
        "instead of overload hash. Restores receive gain ~1 s after unkey.");
    // Antenna flip on TX: hop the RSP2 to the OTHER port while the
    // transmitter is up, so the pan shows that port instead of the blast
    // on the shared feed. With the far port empty that's a calm screen;
    // with the RF sampler (bench plan) on it, it becomes a clean TX
    // monitor. Rides the TX monitor's detection and hang timer.
    txFlipAct_ = sdrMenu_->addAction("Flip to the other antenna on TX");
    txFlipAct_->setCheckable(true);
    txFlipAct_->setChecked(QSettings().value(key::sdrTxAntFlip, false).toBool());
    txFlipAct_->setToolTip(
        "While transmitting, switch the RSP2 to the opposite antenna port\n"
        "(back on the receive port after the TX-monitor hang). Empty port =\n"
        "quiet screen during TX; a TX sampler on that port = clean TX view.\n"
        "Needs TX monitor enabled — it shares the same transmit detection.");
    connect(txFlipAct_, &QAction::toggled, this, [](bool on) {
        QSettings().setValue(key::sdrTxAntFlip, on);
    });
    // Panic arming is TX-scoped by the txTick below — never armed on a
    // plain receive, no matter how hot the band runs the ADC.
    sdr_.setTxPanic(false);
    txMonEnabled_.store(txMonAct_->isChecked(), std::memory_order_relaxed);
    connect(txMonAct_, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::sdrTxMon, on);
        if (!on) sdr_.setTxPanic(false);
        txMonEnabled_.store(on, std::memory_order_relaxed);
        if (!on && txMonOn_) {
            txMonOn_ = false;
            sdr_.setGainLive(txSaveGr_, txSaveLna_);
        }
    });
    // Hang time before RX gain returns. QSK CW unkeys between elements
    // and the Orion's meter poll flaps TX/RX with it — the SDR must NOT
    // chase that (live-found: gain bouncing during QSK strings). Longer
    // hang = calmer QSK at the cost of a deafer beat after the over.
    txMonHangMs_ = QSettings().value(key::sdrTxMonHangS, 1).toInt() * 1000;
    auto* hangMenu = sdrMenu_->addMenu("TX monitor hang");
    styleMenu(hangMenu);
    auto* hangGrp = new QActionGroup(this);
    for (int secs : {1, 2, 3}) {
        auto* a = hangMenu->addAction(QString("%1 s").arg(secs));
        a->setCheckable(true);
        a->setActionGroup(hangGrp);
        a->setChecked(txMonHangMs_ == secs * 1000);
        connect(a, &QAction::triggered, this, [this, secs] {
            txMonHangMs_ = secs * 1000;
            QSettings().setValue(key::sdrTxMonHangS, secs);
            statusBar()->showMessage(
                QString("TX monitor hang %1 s").arg(secs), 4000);
        });
    }
    if (!hangGrp->checkedAction())         // stale setting: default 1 s
        hangGrp->actions().first()->setChecked(true);
    // The fldigi companion window, parked here since its old button
    // became CNTST. The operator never opens it; public-alpha users who
    // had a DIGI button still have a door.
    sdrMenu_->addSeparator();
    connect(sdrMenu_->addAction("Digi (fldigi) window…"), &QAction::triggered,
            this, [this] { openDigiWindow(); });
    setupWinlinkUi(sdrMenu_);                      // right below fldigi
    auto* txTick = new QTimer(this);
    txTick->setInterval(100);
    connect(txTick, &QTimer::timeout, this, [this] {
        if (replayThread_) return;
        const unsigned ov = sdr_.overloadCount();
        const unsigned burst = ov - lastOverloads_;
        lastOverloads_ = ov;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const bool predicted = now - txPredictMs_ < 1500;
        // Overload bursts alone are NOT transmit evidence: a hot band can
        // hold the ADC in sustained overload and fire the same rapid
        // events, and treating that as TX flapped the gain in a 300 ms
        // slam/restore loop (live-found on the first post-restart look:
        // "spikes, drops out, comes back"). TX = the radio says so, or
        // the console keyed it, or keying is predicted; the callback
        // panic still covers a paddle's first ~250 ms until the meter
        // confirms.
        const bool tx = radioTx_ || tuning_ || dvrTxPlayback_ || predicted;
        if (tx) lastTxMs_ = now;
        if (!txMonAct_->isChecked()) {
            panicked_ = false;             // disabled = nothing slams; a
            if (txAntFlipped_) {           // monitor turned off mid-TX:
                txAntFlipped_ = false;     // never strand the RX antenna
                sdr_.setAntennaB(
                    QSettings().value(key::sdrAntennaB, false).toBool());
            }
            return;                        // latched flag was muting Auto
        }                                  // LNA (live-found: stuck LNA 0)
        // Arm the callback's panic slam ONLY around actual transmit
        // context. Armed-at-all-times meant the SWBC-hour band's chronic
        // RX overloads slammed the hardware gains, the restore needed
        // 300 ms of overload silence the band never granted, and the
        // latched panic muted Auto LNA — the one mechanism that would
        // have tamed the band. Display blanked, meter dead, deadlock
        // (live-found 2026-07-16 ~21:00 on 40 m).
        sdr_.setTxPanic(tx || now - lastTxMs_ < 3000);
        if (tx || txMonOn_)
            txCtxMs_.store(now, std::memory_order_relaxed);
        if (burst > 0 && (tx || txMonOn_))
            panicked_ = true;              // callback may have slammed gain
        // Unconfirmed panic: restore the receive gains once the overloads
        // settle — or unconditionally 5 s past the last TX sign; chronic
        // RX overload is Auto LNA's business, not the TX monitor's.
        if (panicked_ && !txMonOn_ && !tx
            && (now - sdr_.lastOverloadMs() > 300
                || now - lastTxMs_ > 5000)) {
            panicked_ = false;
            sdr_.setGainLive(sdr_.gainReduction(), sdr_.lnaState());
        }
        if (tx && !txMonOn_) {
            txMonOn_ = true;
            txSaveGr_ = sdr_.gainReduction();
            txSaveLna_ = sdr_.lnaState();
            sdr_.setGainLive(59, 8);
            // Antenna flip: hop to the port the transmitter is NOT on.
            // The RX port is re-read from settings at both ends so a
            // mid-session A/B change never restores to a stale port.
            if (txFlipAct_->isChecked()) {
                txAntFlipped_ = true;
                sdr_.setAntennaB(
                    !QSettings().value(key::sdrAntennaB, false).toBool());
            }
            statusBar()->showMessage(txAntFlipped_
                ? "TX monitor: gain dropped, antenna flipped"
                : "TX monitor: gain dropped");
        } else if (txMonOn_ && now - lastTxMs_ > txMonHangMs_) {
            txMonOn_ = false;
            panicked_ = false;
            if (txAntFlipped_) {
                txAntFlipped_ = false;
                sdr_.setAntennaB(
                    QSettings().value(key::sdrAntennaB, false).toBool());
            }
            sdr_.setGainLive(txSaveGr_, txSaveLna_);
            iqPeak_.exchange(0.0f);        // don't feed TX peaks to Auto LNA
            {
                const QSignalBlocker b(lnaBox_);
                lnaBox_->setCurrentIndex(txSaveLna_);
            }
            statusBar()->showMessage("TX monitor: receive gain restored",
                                     4000);
        }
    });
    txTick->start();
}

void MainWindow::setupSdrInputActions() {
    connect(antAAct_, &QAction::triggered, this, [this] {
        sdr_.setAntennaB(false);
        QSettings().setValue(key::sdrAntennaB, false);
        statusBar()->showMessage("RSP2 antenna A (Orion)");
    });
    connect(antBAct_, &QAction::triggered, this, [this] {
        sdr_.setAntennaB(true);
        QSettings().setValue(key::sdrAntennaB, true);
        statusBar()->showMessage("RSP2 antenna B (Omni VII)");
    });
    // The antenna entries above have always confirmed themselves in the status
    // bar; the notch never said anything, and since it can only bite inside the
    // AM broadcast band there is nothing to see on the panadapter above 160 m
    // either — checking it on 40 m looks exactly like a dead control. Say what
    // happened, and say it truthfully if the API refused.
    connect(bcNotchAct_, &QAction::toggled, this, [this](bool on) {
        if (!sdr_.setBroadcastNotch(on)) {
            const QSignalBlocker b(bcNotchAct_);
            bcNotchAct_->setChecked(sdr_.broadcastNotch());   // never lie about it
            statusBar()->showMessage(
                QString("RSP2 broadcast notch refused by the API: %1")
                    .arg(QString::fromStdString(sdr_.lastError())), 8000);
            return;
        }
        QSettings().setValue(key::sdrBroadcastNotch, on);
        if (on && !sdr_.notchCanWork())
            statusBar()->showMessage(
                QString("RSP2 broadcast notch ON but INERT at LNA %1 — this "
                        "receiver only switches it in at LNA 0-2. Drop the LNA "
                        "(add IF gain reduction to hold the level) to use it.")
                    .arg(sdr_.lnaState()), 12000);
        else
            statusBar()->showMessage(
                on ? "RSP2 broadcast notch IN — 0.5-1.7 MHz killed at the "
                     "antenna, ahead of the tuner"
                   : "RSP2 broadcast notch out", 6000);
    });
    // Notch mode: the notch plus the only gain the RSP2 will hold it at.
    // Everything here moves the widgets with their signals blocked, so
    // applySdrGain never runs and the operator's own gain stays in
    // sdr/gRdB + sdr/lna, waiting to be handed back.
    connect(notchModeAct_, &QAction::toggled, this,
            [this](bool on) {
        QSettings s;
        s.setValue(key::sdrNotchMode, on);
        int gr, ls;
        if (on) {
            gr = SdrPlaySource::kNotchModeGRdB;
            ls = SdrPlaySource::kNotchModeLna;
            // Auto LNA would walk the LNA straight back out of the notch's
            // reach within a tick or two, silently — it cannot share the
            // wheel with notch mode.
            if (autoLnaBox_->isChecked()) {
                const QSignalBlocker b(autoLnaBox_);
                autoLnaBox_->setChecked(false);
                s.setValue(key::sdrAutoLna, false);
            }
        } else {
            gr = std::clamp(s.value(key::sdrGRdB, 40).toInt(), 20, 59);
            ls = std::clamp(s.value(key::sdrLna, 6).toInt(), 0, 8);
        }
        {
            const QSignalBlocker b1(ifGainSl_), b2(lnaBox_);
            ifGainSl_->setValue(gr);
            lnaBox_->setCurrentIndex(ls);
            ifGainVal_->setText(QString("-%1 dB").arg(gr));
        }
        sdr_.setGainLive(gr, ls);          // gain FIRST — the filter only goes
        bcNotchAct_->setChecked(on);           // in once the LNA is down here
        if (on) sdr_.setBroadcastNotch(true);   // re-assert after the gain move
        statusBar()->showMessage(
            on ? QString("Notch mode ON — LNA %1 / IF -%2 dB, the only gain "
                         "where the RSP2 holds the broadcast filter in "
                         "(-24 dB on the ghosts, measured)").arg(ls).arg(gr)
               : QString("Notch mode off — your gain back: LNA %1 / IF -%2 dB")
                     .arg(ls).arg(gr),
            9000);
    });
}

void MainWindow::setupIqChain() {
    // IQ -> FFT -> panadapter. The spectrum callback runs on the SDR thread, so
    // marshal the result onto the GUI thread before touching the widget.
    // PowerSDR-style offset LO (their if_freq / spur reduction): the RSP2
    // tunes kLoOffsetHz ABOVE the dial, so the zero-IF DC artifact — line,
    // phase-noise hump and recalibration transients — sits at a fixed
    // +60 kHz from the tuned frequency, never on it and never in a passband.
    // 1 MHz capture (2 MS/s, hardware decim 2): dial-centered views to
    // 480 kHz with the DC spike still out of frame (see kLoOffsetHz).
    const int spanHz = kSdrCaptureHz;
    pan_->setSpanHz(spanHz);
    sdrSpanHz_ = spanHz;                              // CW zap peak finder
    pan_->setDialOffsetHz(kLoOffsetHz);
    spectrum_.setOutput([this](const std::vector<float>& db) {
        if (std::getenv("TTC_SELFTEST")) {          // headless evidence the FFT is live
            static int frames = 0;
            if (++frames % 20 == 1) {
                float mn = 1e9f, mx = -1e9f;
                for (float v : db) { mn = std::min(mn, v); mx = std::max(mx, v); }
                std::fprintf(stderr, "[spectrum] frame %d  bins=%zu  min %.1f dB  peak %.1f dB\n",
                             frames, db.size(), mn, mx);
                if (std::getenv("TTC_DCDUMP")) {    // profile the center hump
                    const int c = static_cast<int>(db.size()) / 2;
                    for (int o = -20; o <= 20; o += 2)
                        std::fprintf(stderr, "[dc] %+5d Hz  %.1f dB\n", o * 61, db[c + o]);
                }
            }
        }
        // To the pacer: a short queue, newest kept (more than ~12 frames =
        // the GUI fell behind; a backlog is pure lag, the smoothing is
        // time-based so a dropped frame costs nothing).
        PanadapterWidget::profEmitted.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lk(specQMux_);
            specQ_.push_back(db);
            if (int(specQ_.size()) > PanadapterWidget::profMaxQueue.load())
                PanadapterWidget::profMaxQueue.store(int(specQ_.size()));
            while (specQ_.size() > 12) {
                specQ_.pop_front();
                PanadapterWidget::profDropped.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    specPresent_ = [this, spanHz](std::vector<float>& copy) {
        {
            pan_->setSpectrum(copy);
            // SDR-source S-meter: integrate power across the RX passband.
            // These bins never pass through the radio's AGC or RF gain, so
            // the reading stays honest with RF gain backed down (the Omni
            // VII's own meter pins at the RF-gain floor — unfixable there).
            // gRdB is exact dB by API definition and the LNA states map to
            // published RSP2 gain figures, so riding the SDR gain slider
            // shifts nothing once the one-time cal offset is stored.
            int lo = 0, hi = 0;
            edgesFromRig(rigMode_, rigBwHz_, rigPbtHz_, lo, hi);
            const int    n     = static_cast<int>(copy.size());
            // sdrSpanHz_, not the captured constant: replaying an old
            // 500 ksps capture rescales the member, and a baked 1 MHz
            // span would integrate the wrong bins (review-found).
            const double binHz = double(sdrSpanHz_ > 0 ? sdrSpanHz_
                                                       : spanHz) / n;
            int i0 = n / 2 + static_cast<int>(std::floor((lo - loOffHz_) / binHz));
            int i1 = n / 2 + static_cast<int>(std::ceil((hi - loOffHz_) / binHz));
            i0 = std::clamp(i0, 0, n - 1);
            i1 = std::clamp(i1, i0, n - 1);
            double acc = 0.0;
            for (int i = i0; i <= i1; ++i)
                acc += std::pow(10.0, copy[i] / 10.0);
            if (acc <= 0.0) return;
            // RSP2 LNA-state gain reduction, 0-420 MHz table (SDRplay API spec).
            static const int kRsp2LnaDb[] = {0, 10, 15, 21, 24, 34, 39, 45, 64};
            const double meas = 10.0 * std::log10(acc)
                + sdr_.gainReduction()
                + kRsp2LnaDb[std::clamp(sdr_.lnaState(), 0, 8)];
            // Clipped frames are hash, not signal: while the ADC reports
            // overload (the first ms of TX before the panic slam lands),
            // freeze the display instead of painting the splash. ONLY when
            // the TX monitor is enabled AND a transmission is actually in
            // play — chronic RX overload must stay VISIBLE and must not
            // starve the meter (live-found twice: the SWBC hour held the
            // gate shut and the S-meter read S1 against the Orion's S9).
            {
                const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
                if (txMonEnabled_.load(std::memory_order_relaxed)
                    && nowMs - txCtxMs_.load(std::memory_order_relaxed) < 2000
                    && nowMs - sdr_.lastOverloadMs() < 150) return;
            }
            lastSdrMeasDb_ = meas;
            smeter_->setSdrLevel(meas + sdrCalDb_);
            lastSpectrum_ = std::move(copy);          // CW zap reads this
        }
    };
    spectrum_.setSampleClocked(true);
    spectrum_.setSampleRateHz(spanHz);
    startSpecPacer();
    // CW reader taps the same IQ stream (SDR thread; a no-op until the CW
    // window turns it on). The tuned carrier is always -kLoOffsetHz from
    // the SDR LO, so the decoder's mixer never moves.
    cwDec_ = new CwDecoder(double(spanHz), -double(kLoOffsetHz), this);
    Q_ASSERT(spanHz == kSdrCaptureHz);     // skim_ mixes at this same constant
    cwDecB_ = new CwDecoder(double(spanHz), -double(kLoOffsetHz), this);
    cwDecB_->setEnabled(false);            // SO2V turns it on
    // The consumer chain — runs on the IQ WORKER thread, never on the
    // USB callback (see iqWorker_ in the header for the scar story).
    const auto fanOut = [this](const IqBlock& iq) {
        spectrum_.addSamples(iq);
        // During ADC clip (TX onset) the stream is broadband hash — keep
        // it out of the decoders; the display freeze handles the eyes.
        // Gated on the TX monitor toggle AND real TX context, like the
        // freeze (RX overloads must not gag the skimmer all evening).
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        const bool clipped =
            txMonEnabled_.load(std::memory_order_relaxed)
            && nowMs - txCtxMs_.load(std::memory_order_relaxed) < 2000
            && nowMs - sdr_.lastOverloadMs() < 150;
        if (!clipped) {
            cwDec_->processIq(iq.data(), iq.size());
            cwDecB_->processIq(iq.data(), iq.size());   // no-op unless SO2V
            skim_->processIq(iq.data(), iq.size());
            rttySkim_->processIq(iq.data(), iq.size());
            skimStft_->processIq(iq.data(), iq.size());
        }
#ifdef HAVE_WDSP
        if (sdrRx_) sdrRx_->processIq(iq.data(), iq.size());   // muted on TX
#endif
        iqRec_->feed(iq);
        // Wideband peak for the Auto LNA loop (read+reset by a GUI timer).
        float m = 0.0f;
        for (const auto& z : iq)
            m = std::max({m, std::abs(z.real()), std::abs(z.imag())});
        float cur = iqPeak_.load(std::memory_order_relaxed);
        while (m > cur && !iqPeak_.compare_exchange_weak(
                              cur, m, std::memory_order_relaxed)) {}
        iqProcessedCount_.fetch_add(iq.size(), std::memory_order_relaxed);
    };
    iqWorker_ = QThread::create([this, fanOut] {
        std::unique_lock<std::mutex> lk(iqRingMux_);
        while (!iqWorkerStop_.load(std::memory_order_relaxed)) {
            iqRingCv_.wait_for(lk, std::chrono::milliseconds(200), [this] {
                return !iqRing_.empty()
                    || iqWorkerStop_.load(std::memory_order_relaxed);
            });
            while (!iqRing_.empty()) {
                IqBlock blk = std::move(iqRing_.front());
                iqRing_.pop_front();
                iqRingSamples_ -= blk.size();
                lk.unlock();
                fanOut(blk);
                lk.lock();
            }
        }
    });
    // Decoders must outrank GUI paints, or a busy repaint starves copy.
    iqWorker_->start(QThread::HighPriority);
}

void MainWindow::onIqBlock(const IqBlock& iq) {
    // USB callback: count, copy, go. Anything heavier here and the
    // SDRplay service drops transfers under load. The cap is in
    // SAMPLES: the API delivers small blocks (~1-4 k samples each),
    // and a block-count cap turned the intended 1 s cushion into
    // ~130 ms — any GUI-held lock stall longer than that spliced
    // the stream (live-found: 74% processed on an optimized build).
    iqSampleCount_.fetch_add(iq.size(), std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lg(iqRingMux_);
        iqRing_.push_back(iq);
        iqRingSamples_ += iq.size();
        {
            const int ms = int(iqRingSamples_ / 1000);   // 1 MS/s: samples/1000 = ms
            if (ms > PanadapterWidget::profMaxIqMs.load()) PanadapterWidget::profMaxIqMs.store(ms);
        }
        const size_t cap = size_t(sdrSpanHz_ > 0 ? sdrSpanHz_
                                                 : kSdrCaptureHz) * 2;
        while (iqRingSamples_ > cap && iqRing_.size() > 1) {
            iqRingSamples_ -= iqRing_.front().size();
            iqRing_.pop_front();       // overload: drop oldest, 2 s in
        }
    }
    iqRingCv_.notify_one();
}

void MainWindow::setupIqSource() {
    constexpr double kSampleRate = 2000000.0;
    constexpr int    kDecim =
        static_cast<int>(kSampleRate) / kSdrCaptureHz;
    const int spanHz = kSdrCaptureHz;
    // Replay mode: TTC_IQFILE feeds a band recording through the exact
    // pipeline the RSP2 would (paced to real time; TTC_IQFAST=1 free-runs).
    if (const char* rf = std::getenv("TTC_IQFILE")) {
        QFile* f = new QFile(QString::fromLocal8Bit(rf), this);
        char hdr[32];
        double fRate = 0.0, fCenter = 0.0;
        if (f->open(QIODevice::ReadOnly) && f->read(hdr, 32) == 32
            && std::memcmp(hdr, "TTCIQ0", 6) == 0) {
            std::memcpy(&fRate, hdr + 8, 8);
            std::memcpy(&fCenter, hdr + 16, 8);
            // v2 headers carry the dial; the v1 era captures (all 500
            // ksps) rode a fixed 60 kHz LO offset. An old capture must
            // also rescale the whole pipeline or every decoder runs at
            // half time (dits read double; the rate changed 2026-07-31).
            int fLoOff = fRate < 750000.0 ? 60000 : kLoOffsetHz;
            if (hdr[6] == '2') {
                double fDial = 0.0;
                if (f->read(reinterpret_cast<char*>(&fDial), 8) == 8
                    && fDial > 0.0)
                    fLoOff = int(fCenter - fDial);
            }
            centerHz_ = uint64_t(fCenter) - fLoOff;
            refreshTuneBox();
            sdrLoHz_ = uint64_t(fCenter);       // replay LO is frozen classic
            freqDisp_->setFrequency(centerHz_);
            pan_->setCenterHz(centerHz_);
            if (int(fRate) != spanHz) {
                pan_->setSpanHz(int(fRate));
                sdrSpanHz_ = int(fRate);
                spectrum_.setSampleRateHz(fRate);    // frame period follows
                startSpecPacer();
                cwDec_->setInputRate(fRate);
                skim_->setInputRate(fRate);
                rttySkim_->setInputRate(fRate);
                skimStft_->setInputRate(fRate);
#ifdef HAVE_WDSP
                if (sdrRx_) sdrRx_->setInputRate(fRate);
#endif
            }
            setLoOff(fLoOff);
            const bool fast = std::getenv("TTC_IQFAST") != nullptr;
            const unsigned long paceUs =
                static_cast<unsigned long>(16384.0 * 1e6 / fRate);
            replayThread_ = QThread::create([this, f, fast, paceUs] {
                std::vector<int16_t> raw(16384 * 2);
                IqBlock blk(16384);
                while (!replayStop_.load(std::memory_order_relaxed)) {
                    const qint64 got = f->read(
                        reinterpret_cast<char*>(raw.data()),
                        qint64(raw.size() * 2));
                    if (got < qint64(raw.size() * 2)) break;   // EOF
                    for (size_t i = 0; i < blk.size(); ++i)
                        blk[i] = {raw[2 * i] / 32767.0f,
                                  raw[2 * i + 1] / 32767.0f};
                    spectrum_.addSamples(blk);
                    cwDec_->processIq(blk.data(), blk.size());
                    skim_->processIq(blk.data(), blk.size());
                    rttySkim_->processIq(blk.data(), blk.size());
                    skimStft_->processIq(blk.data(), blk.size());
#ifdef HAVE_WDSP
                    if (sdrRx_) sdrRx_->processIq(blk.data(), blk.size());
#endif
                    if (!fast) QThread::usleep(paceUs);        // real time
                }
                std::fprintf(stderr, "[replay] end of file\n");
            });
            replayThread_->start();
            statusBar()->showMessage(
                QString("REPLAY %1 (%2 MHz)").arg(rf)
                    .arg(centerHz_ / 1e6, 0, 'f', 4));
        } else {
            statusBar()->showMessage(QString("replay: bad file %1").arg(rf));
        }
    } else {
        sdr_.setIqCallback([this](const IqBlock& iq) { onIqBlock(iq); });
    }
    sdr_.setDecimation(kDecim);
    // TTC_NOSDR=1: no SDR at all (layout guard: deterministic screenshots,
    // and it never touches the RSP2 a running console owns).
    if (!replayThread_ && !std::getenv("TTC_NOSDR") && sdr_.apiOk()
        && sdr_.start(static_cast<double>(centerHz_ + kLoOffsetHz), kSampleRate)) {
        sdrLoHz_ = centerHz_ + kLoOffsetHz;
        statusBar()->showMessage(QString("RSP2 panadapter %1 MHz, span %2 kHz  |  rigctld :4532")
                                     .arg(centerHz_ / 1e6, 0, 'f', 4).arg(spanHz / 1000));
        // Delivery meter: a silently starving USB stream is a night-
        // killer — a shared hub segment once delivered 37% of samples
        // and every decoder garbled identically while the radio path
        // read clean (live-found 2026-08-07, a full evening of decoder
        // suspicion later). The console now watches its own feed.
        {
            auto* iqRate = new QTimer(this);
            iqRate->setInterval(5000);
            connect(iqRate, &QTimer::timeout, this, [this] {
                static uint64_t last = 0, lastP = 0;
                const uint64_t now =
                    iqSampleCount_.load(std::memory_order_relaxed);
                const uint64_t nowP =
                    iqProcessedCount_.load(std::memory_order_relaxed);
                const uint64_t d = now - last, dp = nowP - lastP;
                last = now;
                lastP = nowP;
                if (d == 0) return;            // stream not running
                const double nom = double(sdrSpanHz_ > 0 ? sdrSpanHz_ : 1);
                const double pct = 100.0 * double(d) / 5.0 / nom;
                const double ppct = 100.0 * double(dp) / 5.0 / nom;
                if (std::getenv("TTC_SELFTEST"))
                    std::fprintf(stderr,
                                 "[iqrate] usb %.0f%%  processed %.0f%%\n",
                                 pct, ppct);
                if (pct < 95.0)
                    statusBar()->showMessage(
                        QString("⚠ SDR delivering %1% of samples — USB "
                                "starving? decoders unreliable")
                            .arg(pct, 0, 'f', 0), 6000);
                else if (ppct < 95.0)
                    statusBar()->showMessage(
                        QString("⚠ IQ worker at %1% — CPU overloaded, "
                                "decoders lagging")
                            .arg(ppct, 0, 'f', 0), 6000);
            });
            iqRate->start();
        }
        // Unattended capture: TTC_RECIQ=<secs> records from startup (pair
        // with TTC_SELFTEST a little longer to quit cleanly after).
        // TTC_RECIQ_AFTER=<secs> delays the start — the dial begins on
        // the built-in default until the first CAT poll lands, and that
        // sync counts as a dial move, which stops a recording already
        // running (live-found: a 180 s capture cut at 65 s with the
        // startup 7150 in the header).
        if (const char* rs = std::getenv("TTC_RECIQ")) {
            const int secs = atoi(rs);
            const char* ra = std::getenv("TTC_RECIQ_AFTER");
            const int after = ra ? atoi(ra) : 0;
            QTimer::singleShot(after * 1000, this, [this, secs] {
                recIqAct_->setChecked(true);
                QTimer::singleShot(secs * 1000, this, [this] {
                    if (recIqAct_->isChecked())
                        recIqAct_->setChecked(false);
                });
            });
        }
    } else if (!replayThread_) {
        statusBar()->showMessage("SDR unavailable: " + QString::fromStdString(sdr_.lastError()));
    }
}

#endif  // HAVE_SDRPLAY

} // namespace ttc
