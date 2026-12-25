// SPDX-License-Identifier: GPL-2.0-or-later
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

// kLoOffsetHz / edgesFromRig / styleMenu etc. live in MainWindowInternal.h
// now that MainWindow spans several translation units.

// The resolved radio-model choice: TTC_RADIO env overrides the persisted
// picker. "orion" = Ten-Tec Orion 565, "orion2" = Orion II 566 (identical
// ASCII CAT and controls — only the nameplate differs); "omni8"/"omni7" =
// Omni VII 588 (binary CAT, RTS/CTS).
QString radioModelChoice() {
    QString model = qEnvironmentVariable("TTC_RADIO");
    if (model.isEmpty()) model = QSettings().value(key::radioModel, "orion").toString();
    return model;
}

static RadioController* makeRadio(QObject* parent) {
    const QString model = radioModelChoice();
    if (model == "omni8" || model == "omni7")
        return new TenTecOmni7(parent);
    return new TenTecOrion(parent);      // "orion" and "orion2" alike
}

// Window title, operator's re-christening 2026-08-02 (the fleet names
// with their NCC hull numbers — the radios' real Ten-Tec model numbers —
// served 2026-07-16 to 2026-08-02; the ship theme lives on in the
// backdrop gallery).
static QString shipName() {
    const QString model = radioModelChoice();
    if (model == "omni8" || model == "omni7") return "Omni VII Control";
    if (model == "orion2")                    return "Orion II Control";
    return "Orion Control";
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent), radio_(makeRadio(this)), rigctld_(radio_) {
    // No release tag in the source tree = the name alone.
    setWindowTitle((shipName() + QStringLiteral(" " TTC_RELEASE)).trimmed());
    const QString stationCall = QSettings().value(key::stationCallsign, "").toString();

    // The order matters: later sections use widgets the earlier ones made.
    setupWidgets();
    setupTopStrip();
    setupZoom();
    setupDisplayMenu();
    setupDisplaySettings(stationCall);
    setupMarkers();
    setupSpotsMenu(stationCall);
    // The second-deck tools (LOG/CW/SKIM/DIGI/ROT) each build in their own
    // function in MainWindowTools.cpp — one call per feature here, so
    // parallel feature work doesn't collide in this file.
    setupLogUi();
    setupCwUi();
    setupSkimUi(stationCall);
    setupDigiUi();
    setupCwDeckUi();
    setupRttyDeckUi();
    setupRotorUi();
    setupAudio();
    setupSpotFeed();
    setupLogSync();
    setupSpotSources();
    setupFreedvReporting();
#ifdef HAVE_SDRPLAY
    setupSdrMenu();
    setupRadioMenu();
    setupSdrInputs();
    setupIqRecorder();
    setupSdrGain();
    setupTxMonitor();
    setupSdrInputActions();
#endif
    placeSideBoxes();
    setupPanTuning();
    setupModeReports();
    setupNotch();
    setupMeters();
    setupTxBar();
    setupDvr();
    setupTxReports();
    setupReceiveReports();
    setupModeButtons();
    setupBandButtons();
    setupVfos();
    setupReceiveControls();
    setupPanDrags();
    setupFilterBox();
    setupDialFollow();
    setupShortcuts();
    setupRigctld();
#ifdef HAVE_SDRPLAY
    setupIqChain();
    setupIqSource();
    setupReviewHooks();
#endif
    startRadio();
    gateControls();
    setupWattmeter();
    finishLayout();
}

void MainWindow::setupWidgets() {
    pan_ = new PanadapterWidget(this);
    rose_ = new CompassRoseWidget(this);
    tuneCard_ = new TuneBoxWidget(this);
    solarBox_ = new SolarWidget(this);
    connect(pan_, &PanadapterWidget::roseTargetRequested,
            rose_, &CompassRoseWidget::pointAt);
    // GPU panadapter (display/gpuPan; TTC_GPUPAN=0/1 overrides). Falls back
    // to the CPU paint by itself if the GPU path can't start.
    {
        bool gpu = QSettings().value(key::displayGpuPan, true).toBool();
        const QByteArray env = qgetenv("TTC_GPUPAN");
        if (!env.isEmpty()) gpu = env != "0";
        pan_->setGpuEnabled(gpu);
    }
    pan_->setPassband(-1200, 1200);
    pan_->setCenterHz(centerHz_);                  // grid labels need the dial freq
    smeter_ = new SMeterWidget(this);
    // Meter-face lettering names the connected radio (same branch the
    // window title uses).
    smeter_->setWordmark(radio_->caps().dualReceiver ? QStringLiteral("ORION")
                                                     : QStringLiteral("OMNI-VII"));
    panel_  = new ControlPanel(this);
    // Readout colors follow the TX role (matching the routing buttons and
    // panadapter flags): red = the transmitting VFO, green = the other one.
    // Green dimmed to match the red's visual weight — at equal brightness
    // the saturated green reads "bigger" than red at identical pixel size.
    freqDisp_ = new FrequencyDisplay("VFO A", kVfoTxRed, this);
    freqDisp_->setFrequency(centerHz_);            // TX starts on A
    freqDisp_->setTxRole(true);
    freqDispB_ = new FrequencyDisplay("VFO B", kVfoRxGreen, this);
    freqDispB_->setFrequency(7000000);             // real value polled at startup
    curBand_ = bandIndexOf(centerHz_);
    if (curBand_ >= 0) {
        QSettings s;
        curReg_ = std::clamp(
            s.value(QString(key::bandReg).arg(kBands[curBand_].label), 0).toInt(),
            0, kStackCount - 1);
    }
    panel_->showBand(curBand_);
    panel_->showBandStack(curBand_ >= 0 ? curReg_ : -1);
}

void MainWindow::setupTopStrip() {
    // Where everything goes: the layout host (app/LayoutHost). Classic =
    // today's window; MainWindow builds and wires, the host places.
    // ui/layout picks the host at start-up (applies on restart): "classic"
    // (the default) or "panel" (app/PanelLayout, opt-in). TTC_LAYOUT
    // overrides it for tests.
    {
        QString want = QSettings().value(key::uiLayout, "classic").toString();
        if (const char* e = std::getenv("TTC_LAYOUT")) want = QString::fromLocal8Bit(e);
        if (want == "panel") {
            layout_ = std::make_unique<PanelLayout>(this);
        } else {
            if (want != "classic")
                std::fprintf(stderr, "[layout] unknown layout '%s' — using classic\n",
                             qPrintable(want));
            layout_ = std::make_unique<ClassicLayout>(this);
        }
    }
    auto* topStrip = layout_->buttonParent();
    // The meter: Panel gets MeterHost (all four faces, sized by its box).
    // The Original view keeps OUR meter in the top deck, plain, as it always
    // was — click it to cycle its own faces (SmartMTR included). The
    // AetherSDR faces live in the sidebar's METER box instead: the top-deck
    // host's face bar and fixed 266x(arc height) slot stole panadapter
    // (operator, 2026-10-20 — reverts the 2026-10-17 pick).
    if (layout_->isPanel()) {
        meterHost_ = new MeterHost(smeter_, radio_, this);
        layout_->placeMeter(meterHost_);
    } else {
        layout_->placeMeter(smeter_);
    }
    // One ticker updates the clock and keeps the VFO band labels honest
    // (external clients can move the dials any time).
    auto* uiTick = new QTimer(this);
    connect(uiTick, &QTimer::timeout, this, [this] {
        refreshLights();                   // SPOTS / SDR / SKIM / ROT on?
        const QDateTime now = QDateTime::currentDateTime();
        panel_->showClock(now.toUTC().toString("HH:mm:ss' UTC'"),
                          now.toString("HH:mm:ss' local'"));
        const int ba = bandIndexOf(centerHz_);
        freqDisp_->setBandText(ba >= 0 ? QString("%1m").arg(kBands[ba].label)
                                       : QString());
        const int bb = bandIndexOf(vfoBHz_);
        freqDispB_->setBandText(bb >= 0 ? QString("%1m").arg(kBands[bb].label)
                                        : QString());
    });
    uiTick->start(1000);
    topStrip_ = topStrip;              // the tool builders hang things here
    topLay2_  = layout_->toolRow();    // new buttons go here, never the menu row
    // Zoom (log scale, 0 = full span .. 100 = deepest zoom); Ctrl+wheel on
    // the panadapter still works and keeps the slider in sync. Level with
    // the S-meter, spanning VFO B's column: label at B's left edge, slider
    // running to the column's right edge (the VIEW button's edge).
    auto* zoomBlk = new ZoomBlock(topStrip);       // ui/ZoomBlock: label + slider
    zoomBlock_ = zoomBlk;
    auto* zoom = zoomBlk->slider();
    layout_->placeZoom(zoomBlk->layout());
    // Each VFO is a block (ui/VfoBlock): readout on top, its volume, MUTE,
    // LOCK and one extra button (CTUN / VIEW) right below. The block builds
    // the widgets; the wiring stays here.
    auto makeVfoBlock = [&](int i, FrequencyDisplay* disp) {
        auto* blk = new VfoBlock(disp, i, topStrip);
        vfoBlock_[i] = blk;
        volSl_[i] = blk->volume();
        volLbl_[i] = blk->volumeLabel();
        muteBtn_[i] = blk->mute();
        lockBtn_[i] = blk->lock();
        connect(lockBtn_[i], &QToolButton::toggled, this, [this, i](bool on) {
            (i == 0 ? vfoLockA_ : vfoLockB_) = on;
            radio_->setVfoLock(i == 0 ? 'A' : 'B', on);
            pan_->setVfoLocks(vfoLockA_, vfoLockB_);
            statusBar()->showMessage(QString("VFO %1 %2")
                                         .arg(i == 0 ? 'A' : 'B')
                                         .arg(on ? "LOCKED" : "unlocked"));
        });
        return blk;
    };
    auto* colA = makeVfoBlock(0, freqDisp_);
    // CTUN (PowerSDR click-tune): spectrum holds still, the A marker floats
    // like B's; clicking a signal jumps the marker there in place. Off =
    // classic behavior (dial pinned at center, spectrum slides). Sits where
    // B's VIEW button does, balancing the two VFO rows.
    ctunBtn_ = new QToolButton(topStrip);
    ctunBtn_->setText("CTUN");
    ctunBtn_->setCheckable(true);
    ctunBtn_->setFocusPolicy(Qt::NoFocus);
    ctunBtn_->setFixedHeight(19);
    ctunBtn_->setToolTip(
        "Click-tune mode (PowerSDR CTUN): the spectrum stays fixed and the\n"
        "VFO A marker moves as you tune — click a signal and the marker\n"
        "jumps there in place. Zooming in re-centers on the VFO; the display\n"
        "re-centers itself when the marker nears an edge.\n"
        "Off: classic view — VFO A pinned at center, spectrum slides.");
    ctunBtn_->setStyleSheet(       // padding 4px not 8: the A row is the top
        "QToolButton { background: " CLR_FIELD "; border: 1px solid " CLR_LINE ";"
        " border-radius: 3px; color: " CLR_LABEL "; font-size: 10px; font-weight: bold;"
        " padding: 0 4px; }"       // strip's width driver — keep the ruler happy
        "QToolButton:hover { border-color: " CLR_HOVER "; }"
        "QToolButton:checked { background: #2f6d9e; border-color: " CLR_ACCENT ";"
        " color: #eaf6ff; }");
    {
        const QSignalBlocker b(ctunBtn_);
        ctunBtn_->setChecked(QSettings().value(key::tuneCtun, false).toBool());
    }
    ctun_ = ctunBtn_->isChecked();
    connect(ctunBtn_, &QToolButton::toggled, this, [this](bool on) {
        ctun_ = on;
        QSettings().setValue(key::tuneCtun, on);
        if (!on) {
            // Back to classic: re-center the capture on the dial.
            pan_->setViewShiftHz(0);
#ifdef HAVE_SDRPLAY
            if (sdrLoHz_) {
                sdrLoHz_ = centerHz_ + kLoOffsetHz;
                sdr_.setCenterFrequency(static_cast<double>(sdrLoHz_));
            }
#endif
            setLoOff(kLoOffsetHz);
        }
        statusBar()->showMessage(
            on ? "CTUN: spectrum fixed — VFO A floats (click-tune)"
               : "CTUN off: VFO A centered, spectrum follows the dial");
    });
    colA->addRowButton(ctunBtn_);
    layout_->placeVfo(0, colA->layout());
    routing_ = new RoutingPanel(topStrip);
    layout_->placeRouting(routing_);
    auto* colB = makeVfoBlock(1, freqDispB_);
    // VIEW: show/hide VFO B on the panadapter — declutters the display when
    // the sub VFO isn't in play. B keeps tracking underneath; right-clicking
    // to drop B on a station turns the view back on.
    bViewBtn_ = new QToolButton(topStrip);
    bViewBtn_->setText("VIEW");
    bViewBtn_->setCheckable(true);
    bViewBtn_->setFocusPolicy(Qt::NoFocus);
    bViewBtn_->setFixedHeight(19);
    bViewBtn_->setToolTip("Show VFO B on the panadapter (uncheck to hide it "
                          "when the second VFO isn't needed)");
    bViewBtn_->setStyleSheet(
        "QToolButton { background: " CLR_FIELD "; border: 1px solid " CLR_LINE ";"
        " border-radius: 3px; color: " CLR_LABEL "; font-size: 10px; font-weight: bold;"
        " padding: 0 8px; }"
        "QToolButton:hover { border-color: " CLR_HOVER "; }"
        "QToolButton:checked { background: #2f6d9e; border-color: " CLR_ACCENT ";"
        " color: #eaf6ff; }");
    bViewBtn_->setChecked(QSettings().value(key::displayShowVfoB, true).toBool());
    pan_->setVfoBVisible(bViewBtn_->isChecked());
    connect(bViewBtn_, &QToolButton::toggled, this, [this](bool on) {
        QSettings().setValue(key::displayShowVfoB, on);
        pan_->setVfoBVisible(on);
        statusBar()->showMessage(on ? "VFO B shown on the panadapter"
                                    : "VFO B hidden from the panadapter");
    });
    colB->addRowButton(bViewBtn_);
    layout_->placeVfo(1, colB->layout());
    layout_->finishVfos(colA->layout(), colB->layout());
}

void MainWindow::setupZoom() {
    auto* zoom = zoomBlock_->slider();
    // The zoom scale's top is band-aware: inside a ham band, full-left is
    // the band overview itself, so the knob has zero dead travel — the
    // first nudge right leaves the frame and starts zooming. A
    // capture-wide top left an inch of travel that all mapped to "wider
    // than the band" and read as a hitch (live-found). Out of band, or on
    // 60 m, the top is the capture-wide maximum as before.
    auto zoomTopSpan = [this] {
        const int frame = bandFrameSpanHz();
        return frame > 0 ? std::min(frame, pan_->maxViewSpanHz())
                         : pan_->maxViewSpanHz();
    };
    auto spanFromSlider = [this, zoomTopSpan](int v) {
        const int top = zoomTopSpan();
        const double ratio = double(pan_->minViewSpanHz()) / top;
        return static_cast<int>(std::lround(top * std::pow(ratio, v / 100.0)));
    };
    auto sliderFromSpan = [this, zoomTopSpan](int spanHz) {
        const int top = zoomTopSpan();
        const double ratio = double(pan_->minViewSpanHz()) / top;
        const double f = std::log(double(spanHz) / top) / std::log(ratio);
        return std::clamp(static_cast<int>(std::lround(f * 100.0)), 0, 100);
    };
    connect(zoom, &QSlider::valueChanged, this,
            [this, zoom, spanFromSlider](int v) {
        const int spanHz = spanFromSlider(v);
        // Zooming OUT to (or past) the band's width lands on the band
        // overview — the whole-band view is the terminal zoomed-out state
        // inside a ham band. Without this, zoom-out went classic and
        // expanded around wherever the last click left the dial: a view
        // wider than the band and off its center (live-found). Otherwise
        // the slider is manual zoom: exit the band overview exactly like
        // Ctrl+wheel does (the "deliberate way out" must not depend on
        // which zoom control the operator reached for).
        if (zoomToBandFrame(spanHz)) {
            // The overview IS this band's "fully out" — park the knob at
            // full-left instead of yanking it back to the frame span's
            // nominal position (which read as a stuck slider, live-found).
            const QSignalBlocker b(zoom);
            zoom->setValue(0);
        } else if (frameCenterHz_ != 0 && spanHz != frameSpanHz_)
            exitBandFrame(spanHz);
        else
            pan_->setViewSpanHz(spanHz);
        statusBar()->showMessage(
            QString("zoom -> span %1 kHz").arg(pan_->viewSpanHz() / 1000.0, 0, 'f', 1));
    });
    connect(pan_, &PanadapterWidget::viewSpanChanged, this,
            [zoom, sliderFromSpan](int spanHz) {
                QSignalBlocker block(zoom);
                zoom->setValue(sliderFromSpan(spanHz));
            });
}

void MainWindow::placeSideBoxes() {
    txBar_ = new TxBar(this);
    {
        QSettings s;
        txBar_->setAmpMode(s.value(key::ampEnabled, false).toBool(),
                           s.value(key::ampLimit, 40).toInt());
    }
    // The rose, tuner card and solar block are sidebar boxes in both views.
    // SOLAR has no grid button: DISPLAY ▾ → "Solar data (NOAA)" is its
    // switch (operator, 2026-10-19 — one tick for the poller AND the box,
    // and the freed grid cell went to METER).
    layout_->placeSideBox("rose", "COMPASS ROSE", "ROSE", rose_);
    layout_->placeSideBox("tuner", "TUNER / AMP", "TUNER", tuneCard_);
    layout_->placeSideBox("solar", "SOLAR", QString(), solarBox_);
#ifdef HAVE_AETHER_METERS
    // Original view: AetherSDR's meters as a sidebar box of their own, at
    // the box's size and with the cross-needle the fixed top-deck host
    // can't fit — float it out, move it, hide it like any other pane. Our
    // own meter stays in the top deck (one widget, one host).
    if (!layout_->isPanel()) {
        MeterHost::Options bo;
        bo.console = false;
        bo.faceKey = "classic/side/meterFace";
        meterBox_ = new MeterHost(smeter_, radio_, bo, this);
        layout_->placeSideBox("meter", "METER", "METER", meterBox_);
    }
#endif
    // FILTER (2026-12-15): the radio's own width presets, width only — never
    // PBT, never remembered per mode (see ui/FilterBox.h).
    filterBox_ = new FilterBox(this);
    layout_->placeSideBox("filter", "FILTER", "FILTER", filterBox_);
    layout_->placeSideBox("audio", "AUDIO", "AUDIO", audioPanel_, /*tail=*/true);
    layout_->placeMain(pan_, txBar_, panel_);
    setCentralWidget(layout_->central());
}

void MainWindow::setupRigctld() {
    // Start the interop seam. Clients (cqrlog/WSJT-X/fldigi/GridTracker) connect
    // here. TTC_RIGCTLD_PORT overrides for side-by-side protocol testing.
    const char* rcpEnv = std::getenv("TTC_RIGCTLD_PORT");
    const bool listening = rigctld_.listen(rcpEnv ? quint16(atoi(rcpEnv)) : 4532);
    statusBar()->showMessage(
        listening ? "rigctld emulation on :4532  |  radio: not connected (wire /dev/orion)"
                  : "FAILED to bind :4532 (already in use? stop flrig/rigctld)");
}

#ifdef HAVE_SDRPLAY
void MainWindow::setupReviewHooks() {
    // Headless verification: TTC_SKIMVIEW=<png path> opens the SKIM
    // waterfall at startup and grabs it near the end of the selftest —
    // pairs with TTC_IQFILE so the view can be eyeballed against a
    // ground-truth capture without a WM.
    if (const char* sv = std::getenv("TTC_SKIMVIEW")) {
        const QString png = QString::fromLocal8Bit(sv);
        QTimer::singleShot(0, this, [this] { openSkimView(); });
        if (png.endsWith(QLatin1String(".png"))) {
            int delayMs = 20000;
            if (const char* st = std::getenv("TTC_SELFTEST"))
                delayMs = std::max(1000, atoi(st) * 1000 - 2000);
            QTimer::singleShot(delayMs, this, [this, png] {
                if (skimView_) skimView_->grab().save(png);
            });
        }
    }
    // TTC_PANSPAN=<Hz>: zoom the panadapter to that span shortly after
    // startup (headless trace-look review on a capture, e.g. 12000 to see
    // an SSB voice's harmonic comb for De-comb).
    if (const char* ps = std::getenv("TTC_PANSPAN")) {
        const int span = atoi(ps);
        if (span > 0)
            QTimer::singleShot(2500, this, [this, span] { pan_->setViewSpanHz(span); });
    }
    // TTC_CONTEST=1: flip contest mode on at startup (pairs with
    // TTC_SCREENSHOT to review the deck headless; a pre-seeded
    // contest.db + contest/currentId make it open on a real contest).
    // TTC_QTCDEMO=1: the QTC Receive page with a sample block, no keying.
    if (std::getenv("TTC_QTCDEMO"))
        QTimer::singleShot(500, this, [this] {
            auto* d = new QtcDialog(nullptr, {}, {}, this);
            d->setAttribute(Qt::WA_DeleteOnClose);
            d->demoReceive();
        });
    // TTC_CWDECK=1: the CW deck up at startup (headless review).
    if (std::getenv("TTC_CWDECK"))
        QTimer::singleShot(0, this, [this] {
            if (cwDeckBtn_) cwDeckBtn_->setChecked(true);
        });
    // TTC_RTTYDECK=1: the RTTY deck up at startup (headless review).
    if (std::getenv("TTC_RTTYDECK"))
        QTimer::singleShot(0, this, [this] {
            if (rttyDeckBtn_) rttyDeckBtn_->setChecked(true);
        });
    if (std::getenv("TTC_CONTEST"))
        QTimer::singleShot(0, this, [this] {
            if (contestBtn_) contestBtn_->setChecked(true);  // real path
            // TTC_DECKTYPE=<partial>: type it into the deck's CALL box, as
            // keystrokes would (the super-check + N+1 row fills) — the
            // window-growth check (live-found 2026-10-22).
            // TTC_DECKPRAC=1: press PRAC as the operator would.
            if (std::getenv("TTC_DECKPRAC"))
                QTimer::singleShot(1200, this, [this] {
                    for (auto* b : findChildren<QPushButton*>())
                        if (b->text() == QLatin1String("PRAC")) { b->click(); break; }
                });
            // TTC_DECKKEYS="Return,Space,...": key presses to the focused
            // widget, 400 ms apart, after TTC_DECKTYPE; MOX changes print.
            if (const char* k = std::getenv("TTC_DECKKEYS")) {
                connect(txBar_, &TxBar::moxToggled, this, [](bool on) {
                    std::fprintf(stderr, "[deckkeys] MOX %s\n", on ? "ON" : "off");
                });
                const QStringList keys = QString::fromLatin1(k).split(',');
                for (int i = 0; i < keys.size(); ++i)
                    QTimer::singleShot(2200 + 400 * i, this, [this, key = keys[i]] {
                        QWidget* f = QApplication::focusWidget();
                        const int code = key == "Return" ? Qt::Key_Return : key == "Space" ? Qt::Key_Space
                                       : key == "Tab" ? Qt::Key_Tab : int(QKeySequence(key)[0].key());
                        const QString txt = key == "Space" ? QStringLiteral(" ") : QString();
                        std::fprintf(stderr, "[deckkeys] %s -> focus %s", qPrintable(key),
                                     f ? f->metaObject()->className() : "none");
                        QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier, txt);
                        QKeyEvent rel(QEvent::KeyRelease, code, Qt::NoModifier, txt);
                        if (f) { QApplication::sendEvent(f, &press); QApplication::sendEvent(f, &rel); }
                        QWidget* g = QApplication::focusWidget();
                        QString val;
                        if (auto* le = qobject_cast<QLineEdit*>(g)) val = le->text() + " (hint " + le->placeholderText() + ")";
                        std::fprintf(stderr, " -> now %s '%s'\n", g ? qPrintable(g->objectName().isEmpty() ? g->metaObject()->className() : g->objectName()) : "none", qPrintable(val));
                    });
            }
            if (const char* t = std::getenv("TTC_DECKTYPE"))
                QTimer::singleShot(1500, this, [this, t] {
                    if (auto* e = findChild<QLineEdit*>("entryCall")) {
                        e->setText(QString::fromLatin1(t));
                        emit e->textEdited(e->text());
                    }
                });
        });
}
#endif

void MainWindow::startRadio() {
    // Open the radio so click-to-tune / drag-to-filter actually reach it, and
    // poll its VFO so the panadapter follows the physical dial. Device path:
    // TTC_RADIO_DEV env > radio/device setting. There is no built-in default —
    // an unconfigured station gets Station setup, not a guess at its wiring.
    const char* devEnv = std::getenv("TTC_RADIO_DEV");
    const std::string radioDev = devEnv
        ? devEnv
        : QSettings().value(key::radioDevice).toString().toStdString();
    radioDevUsed_ = QString::fromStdString(radioDev);
    radioUp_ = radio_->open(radioDev);
    if (radioUp_) {
        radio_->queryFrequency(Rx::Main);            // one-shot sync at startup
        radio_->queryFrequency(Rx::Sub);             // VFO B readout
        radio_->queryVfoAssignment();                // routing matrices
        radio_->queryAntennaRouting();
        radio_->queryMode(Rx::Main);
        radio_->queryMode(Rx::Sub);                  // transfers carry the mode
        radio_->queryFilter(Rx::Sub);                // B's on-screen filter width
        radio_->queryFilter(Rx::Main);
        queryRxControls(Rx::Main);                   // sync the control sidebar
        radio_->queryNotch(Rx::Main);                // syncs notch center/width/engage
        radio_->queryTxPower();                      // syncs the TX bar
        radio_->queryTxAudio();
        radio_->queryAfVolume(Rx::Sub);              // AUDIO panel (?UM in TxAudio)
        radio_->queryAudioRouting();
        // The startup burst can flood the Orion's UART servicing and drop a
        // few query responses — re-ask for the audio state once it settles.
        // (Seen live: mic slider stuck at 0 against the radio's 51 because
        // the barrage ate the ?TM answer.)
        QTimer::singleShot(2500, this, [this] {
            if (radio_->caps().dualReceiver) queryRxControls(Rx::Sub);   // fills the SUB cache
            radio_->queryAfVolume(Rx::Main);
            radio_->queryAfVolume(Rx::Sub);
            radio_->queryAudioRouting();
            radio_->queryTxAudio();                  // mic / proc / TX BW / monitor
        });
        radio_->queryAuxInputGain();
        radio_->queryTuner();
        radio_->queryVfoLock('A');
        radio_->queryVfoLock('B');
        awaitingFreq_ = true;
        freqQueryAge_.start();
        auto* poll = new QTimer(this);
        connect(poll, &QTimer::timeout, this, [this] {
            if (!radio_->connected()) return;
            ++pollTick_;
            // 1 s rotation at 200 ms/tick, sized to the Orion's ~100 ms UART
            // servicing cycle: 2 Hz S-meter, 2 Hz frequency, mode and filter
            // alternating at 0.5 Hz each. Every 5 s one S-meter slot is lent
            // to the AGC/RF-gain/attenuator round-robin so front-panel knob
            // changes eventually reflect in the sidebar.
            const int phase = pollTick_ % 5;
            // Burst (B): while the dial is actively moving, lend the two
            // S-meter slots to frequency so the pan tracks the knob at ~4 Hz
            // instead of 2. Pure slot reallocation — total query rate is
            // unchanged, so no extra UART load; the S-meter just goes stale
            // for the <800 ms you're spinning, which you can't read anyway.
            const bool burst =
                sinceDialMove_.isValid() && sinceDialMove_.elapsed() < 800;
            if ((phase == 1 || phase == 3) && !burst) {
                if (pollTick_ % 25 == 3) {
                    // Sidetone pitch rides OUTSIDE the wheel: it steers the
                    // reader's mixer, the zero-beat target and the pitch
                    // meter's notch guard, so a front-panel change has to
                    // land in seconds, not the ~70 s a full 14-slot lap
                    // takes. One query — the other six stay on the wheel,
                    // because this link also carries the S-meter and dial.
                    const bool cwOpen = cwWin_ && cwWin_->isVisible();
                    if (cwOpen) radio_->queryCwPitch();
                    switch ((pollTick_ / 25) % 14) {
                        case 0:  radio_->queryAgc(rxTarget_);
                                 radio_->queryAgcThreshold(rxTarget_); break;
                        case 9:  radio_->queryAgcHang(rxTarget_);
                                 radio_->queryAgcDecay(rxTarget_);     break;
                        case 1:  radio_->queryRfGain(rxTarget_);     break;
                        case 2:  radio_->queryAttenuator(rxTarget_); break;
                        case 3:  radio_->queryPreamp(rxTarget_);     break;
                        case 4:  radio_->queryTxPower();            break;
                        case 5:  radio_->queryVfoAssignment();      break;
                        case 6:  radio_->queryAntennaRouting();     // Orion ?KA
                                 radio_->queryAntenna();            // Omni ?C1V
                                 break;
                        case 7:  radio_->queryAfVolume(Rx::Main);   // front-panel knobs
                                 radio_->queryAfVolume(Rx::Sub);    break;
                        case 8:  radio_->queryAudioRouting();       break;
                        case 10: radio_->queryTxFilter();           // front-panel TX
                                 radio_->querySpeechProc();         // audio changes
                                 radio_->queryMicGain();
                                 break;
                        case 11: radio_->queryVfoLock('A');         // front-panel lock
                                 radio_->queryVfoLock('B');         // button presses
                                 break;
                        case 12: if (cwOpen) radio_->queryCw();     // the rest of
                                 break;                             // the CW panel
                        default: radio_->queryNotch(Rx::Main);      break;
                    }
                } else {
                    radio_->querySMeter();
                }
                return;
            }
            if (phase == 2) {
                switch ((pollTick_ / 5) % 5) {       // main mode/filter, VFO B side
                    case 0:  radio_->queryMode(Rx::Main);      break;
                    case 1:  radio_->queryFilter(Rx::Main);    break;
                    case 2:  radio_->queryFrequency(Rx::Sub);  break;
                    case 3:  radio_->queryMode(Rx::Sub);       break;
                    default: radio_->queryFilter(Rx::Sub);     break;
                }
                return;
            }
            // Only one ?AF in flight: the Orion's response tail runs ~110 ms. Re-arm
            // after 600 ms anyway in case a response was dropped.
            if (awaitingFreq_ && freqQueryAge_.elapsed() < 600) return;
            radio_->queryFrequency(Rx::Main);
            awaitingFreq_ = true;
            freqQueryAge_.restart();
        });
        poll->start(200);
    } else {
        statusBar()->showMessage("radio: could not open " + QString::fromStdString(radioDev));
    }
}

void MainWindow::gateControls() {
    // Capability gating — gray out what the connected radio can't do rather
    // than leave live-looking controls that silently do nothing. Omni 8:
    // single receiver, no hardware NB, no manual notch/SAF, and the whole
    // TX-audio/power/tuner group answers only in REMOTE mode.
    // TX CAT controls track their own capability (Omni VII: REMOTE only),
    // not the receiver count — a single-receiver radio in remote mode still
    // drives power/mic/proc/tune.
    txBar_->setCatTxControlsEnabled(radio_->caps().catTxControls);
    if (!radio_->caps().dualReceiver) {
        panel_->setReducedCatSet(true);
        volSl_[1]->setEnabled(false);              // one receiver: B has no audio
        volLbl_[1]->setEnabled(false);
        muteBtn_[1]->setEnabled(false);
        audioPanel_->setEnabled(false);            // Orion output routing / monitor
        routing_->setSplitOnly(true);              // ANT + sub rows are Orion-only

        // Omni VII over Ethernet: the dead B row becomes the PC volume —
        // the computer-side playback level of the RIP receive audio. Two
        // different jobs side by side: the A slider is the radio's AF (feeds
        // the 8-bit RIP stream — keep it healthy-high for S/N), this one is
        // how loud the computer plays it. Gain is applied in-process in
        // RipAudio; the old B handlers (sub-AF, a no-op on the Omni anyway)
        // are disconnected first.
        if (radioDevUsed_.startsWith("udp:")) {
            // Re-apply saved TX shaping (EQ tilt + low-end rolloff) once per
            // connect — but only if the operator has ever set them, so an
            // untouched radio keeps its own menu values.
            {
                QSettings s;
                if (s.contains(key::txEqDb))
                    radio_->setTxEq(s.value(key::txEqDb).toInt());
                if (s.contains(key::txRolloffHz))
                    radio_->setTxRolloff(s.value(key::txRolloffHz).toInt());
            }
            // The routing panel's antenna matrix becomes the Omni's *C1V
            // relay (RX column + TX column) — probe-verified: binary d0,
            // ?C1V answers and the relay really switches. Buttons light from
            // the radio's answer, not the click.
            routing_->setOmniMode(true);
            connect(routing_, &RoutingPanel::omniAntennaEdited, this,
                    [this](int sel) {
                        radio_->setAntenna(sel);
                        radio_->queryAntenna();      // confirm from the radio
                        static const char* names[] = {
                            "ANT 1 (RX+TX)", "ANT 2 (RX+TX)",
                            "RX aux, TX ANT 1", "RX aux, TX ANT 2"};
                        statusBar()->showMessage(
                            QString("antenna: %1").arg(names[sel]));
                    });
            connect(radio_, &RadioController::antennaReported, routing_,
                    &RoutingPanel::showOmniAntenna);
            radio_->queryAntenna();          // light the buttons from the radio
            // DVR over Ethernet: the radio's RX audio exists only as the RIP
            // stream (the SignaLink carries the Orion), so off-air record
            // taps what you hear — the RIP playback sink's monitor. Over-air
            // playback (VK/retransmit) would key the Omni while playing into
            // the Orion's line-in = dead air; radioSink_ stays empty so those
            // paths refuse (with a remote-aware message at the two sites).
            const QString ripSink =
                QSettings().value(key::radioRipSink).toString().trimmed();
            radioSource_ = (ripSink.isEmpty() ? QStringLiteral("@DEFAULT_SINK@")
                                              : ripSink) + ".monitor";
            radioSink_.clear();

            volSl_[1]->disconnect();
            muteBtn_[1]->disconnect();
            const int pc = QSettings().value(key::radioRipVolume, 100).toInt();
            volSl_[1]->setEnabled(true);
            volLbl_[1]->setEnabled(true);
            muteBtn_[1]->setEnabled(true);
            {
                const QSignalBlocker b(volSl_[1]);
                volSl_[1]->setValue(pc);
            }
            volLbl_[1]->setText(QString::number(pc));
            vol_[1] = pc;
            volSl_[1]->setStyleSheet(
                CSS_SLIDER_MEDIUM("#5dbf7a"));
            volSl_[1]->setToolTip(
                "PC volume — how loud the computer plays the radio's RIP\n"
                "receive audio. The A slider is the radio's AF, which also\n"
                "feeds the 8-bit stream: keep AF healthy-high for clean\n"
                "audio and trim your listening level here.");
            muteBtn_[1]->setToolTip("Mute the computer's RIP audio "
                                    "(radio AF untouched)");
            connect(volSl_[1], &QSlider::valueChanged, this, [this](int v) {
                volLbl_[1]->setText(QString::number(v));
                vol_[1] = v;
                if (muted_[1]) {                    // touch = unmute
                    muted_[1] = false;
                    const QSignalBlocker b(muteBtn_[1]);
                    muteBtn_[1]->setChecked(false);
                }
                QSettings().setValue(key::radioRipVolume, v);
                radio_->setRipVolume(v);
                statusBar()->showMessage(QString("PC volume -> %1").arg(v));
            });
            connect(muteBtn_[1], &QToolButton::toggled, this, [this](bool on) {
                muted_[1] = on;
                if (on) {
                    preMute_[1] = vol_[1];
                    radio_->setRipVolume(0);
                } else {
                    radio_->setRipVolume(preMute_[1]);
                    vol_[1] = preMute_[1];
                    const QSignalBlocker b(volSl_[1]);
                    volSl_[1]->setValue(preMute_[1]);
                    volLbl_[1]->setText(QString::number(preMute_[1]));
                }
                statusBar()->showMessage(
                    QString("PC audio %1").arg(on ? "MUTED" : "unmuted"));
            });
        }
    }
}

void MainWindow::finishLayout() {
    // First run on a new station: open the setup dialog once the window is
    // up (alpha testers must point the console at THEIR hardware — the
    // settings defaults are this station's). Completing it stamps
    // setup/done; afterwards it lives in SDR menu → Station setup…
    // Never under selftest: a modal dialog wedges the offscreen harness
    // (its clean config always looks like a first run).
    if (!QSettings().contains(key::setupDone) && !std::getenv("TTC_SELFTEST"))
        QTimer::singleShot(800, this, &MainWindow::openSetup);
    layout_->finish();                  // restore the saved box arrangement
    // The SOLAR box answers to the DISPLAY tick, not to a saved box state:
    // after finish(), or restoreState() would have the last word.
    layout_->setSideBoxVisible(
        "solar", QSettings().value(key::displaySolar, true).toBool());
    // DISPLAY panel's sidebar picker: unticked buttons stay out of the
    // grid (sidebar/hidden, shared by both views). DISPLAY itself can't
    // be unticked — it is the way back to this list.
    {
        QStringList hidden = QSettings().value(key::sidebarHidden).toStringList();
        hidden.removeAll(QStringLiteral("DISPLAY"));
        layout_->setHiddenSideButtons(hidden);
        QStringList names = layout_->sideButtonNames();
        names.removeAll(QStringLiteral("DISPLAY"));
        dispPanel_->setSidebarButtons(names, hidden);
        connect(dispPanel_, &DisplayPanel::sidebarHiddenChanged, this,
                [this](const QStringList& h) {
                    // Names this view doesn't have (the other view's boxes)
                    // keep their saved state.
                    QStringList all = QSettings().value(key::sidebarHidden).toStringList();
                    const QStringList mine = layout_->sideButtonNames();
                    all.erase(std::remove_if(all.begin(), all.end(),
                                             [&](const QString& n) { return mine.contains(n); }),
                              all.end());
                    all += h;
                    QSettings().setValue(key::sidebarHidden, all);
                    layout_->setHiddenSideButtons(h);
                });
    }
}

// Re-read spots/{host,port,login} and point the feed at them, live.
void MainWindow::applyClusterSettings() {
    QSettings s;
    const QString  host  = s.value(key::spotsHost, "dxc.ve7cc.net").toString();
    const quint16  port  = static_cast<quint16>(s.value(key::spotsPort, 23).toUInt());
    const QString  login = s.value(key::spotsLogin,
                                   s.value(key::stationCallsign, "")).toString();
    spotClient_.configure(host, port, login);
    if (spotSrcAct_)                             // the SPOTS ▾ readout line
        spotSrcAct_->setText(QString("source: %1:%2 as %3")
                                 .arg(host).arg(port).arg(login));
    if (spotsOnAct_ && spotsOnAct_->isChecked()) {
        spotClient_.setEnabled(false);           // drop the old node
        spotClient_.setEnabled(true);            // ... and log in to the new one
    }
}

void MainWindow::openSetup() {
    const QString keyerDev =
        (cwWin_ && cwWin_->keyerOpen())
            ? QSettings().value(key::cwPort).toString() : QString();
    SetupDialog dlg(radioDevUsed_, keyerDev, meterDevUsed_, radioUp_, this);
    if (dlg.exec() == QDialog::Accepted) {
        // The keyer choice applies NOW: it is the one setting whose whole
        // point is "make CW come out of a different thing", and silently
        // deferring it reads as the selector doing nothing.
        if (cwWin_) cwWin_->reloadKeyer();
        weather_.start();                  // new ZIP / grid / units
        // (The cluster node left Setup for SPOTS ▾ → Cluster node, 2026-10-28.)
        statusBar()->showMessage(
            "setup saved — the keyer applies now; "
            "radio changes apply on the next launch", 8000);
    }
}

MainWindow::~MainWindow() {
    stopManualTune();                            // never leave a carrier up
    if (liveMic_) setLiveMic(false);             // front mic back for next time
    dvr_->stop();                                // finalize an in-flight take
    if (dvrTxPlayback_) {
        radio_->setPtt(false);                   // never leave the rig keyed
        if (dvrAutoDig_) setDigitalMode(false);  // nor on line-in with mic parked
    }
    saveBandMemory();                            // remember this band across runs
    if (iqRec_ && iqRec_->active()) iqRec_->stop();  // finalize the file
    if (replayThread_) {                         // same teardown-order rule
        replayStop_.store(true, std::memory_order_relaxed);
        replayThread_->wait(2000);
    }
#ifdef HAVE_SDRPLAY
    // Stop the SDRplay streaming thread (Uninit drains callbacks) BEFORE the
    // spectrum_/dsp members it references are destroyed. Without this, member
    // teardown order frees the FFT under a still-running callback (use-after-free).
    sdr_.stop();
    // Then the fan-out worker (producer is quiet now), same rule: it
    // references spectrum_/decoders and must die before they do.
    if (iqWorker_) {
        iqWorkerStop_.store(true, std::memory_order_relaxed);
        iqRingCv_.notify_all();
        iqWorker_->wait(2000);
    }
#endif
    // The tool windows are our children; delete them here, with every IQ
    // producer quiet, a moment before child destruction would.
    delete cwWin_;    cwWin_ = nullptr;
    delete skimWin_;  skimWin_ = nullptr;
    delete skimView_; skimView_ = nullptr;
    delete digiWin_;  digiWin_ = nullptr;
}

// One choke point for the VOACAP overlay: run the engine only when the
// inputs can matter, and never twice for the same (UTC hour, band, SSN)
// key. The overlay draws only on map backdrops, but the forecast is
// computed whenever enabled so switching to a map shows it instantly.
void MainWindow::maybeRunVoacap() {
    if (!voacapEnabled_ || voacap_.busy()) return;
    const QString missing = Voacap::engineMissing();
    if (!missing.isEmpty()) {
        if (!voacapWarned_) {
            voacapWarned_ = true;
            statusBar()->showMessage("VOACAP overlay: " + missing, 12000);
        }
        return;
    }
    const int ssn = solarClient_.data().ssn;
    if (ssn <= 0) {
        // Starving for solar data is a state the operator can't see —
        // say it once instead of silently skipping every recheck.
        if (!voacapSsnWarned_) {
            voacapSsnWarned_ = true;
            statusBar()->showMessage(
                "VOACAP: waiting for solar data (SSN) from NOAA", 8000);
        }
        return;
    }
    voacapSsnWarned_ = false;
    if (curBand_ < 0 || is60m(curBand_)) return;
    double la = 0.0, lo = 0.0;
    const QString grid =
        QSettings().value(key::stationGrid, "").toString().trimmed();
    if (!CtyLookup::gridToLatLon(grid, la, lo)) return;
    const int hour = QDateTime::currentDateTimeUtc().time().hour();
    const quint64 key = quint64(hour) * 1000000ull
        + quint64(curBand_) * 1000ull + quint64(ssn);
    if (key == voacapKey_) return;
    voacapKey_ = key;
    const double fMHz =
        (kBands[curBand_].loHz + kBands[curBand_].hiHz) / 2.0 / 1e6;
    voacap_.request(la, lo, fMHz, ssn, std::clamp(lastTxPwr_, 1, 200));
}

#ifdef HAVE_SDRPLAY
// The GUI side of the spectrum pacer (see specQ_): one frame per tick on a
// precise timer whose interval steers the queue toward 2 frames of slack —
// a little faster when frames pile up (a late tick, the sample clock a hair
// ahead), a little slower when it runs dry. Steering instead of dropping:
// the first cut shed ~3 frames/s whenever a tick ran late, and each shed
// frame was a visible skip in the 3D scroll (live, 2026-10-16). Frames are
// only thrown away after a real stall (> 8 queued).
void MainWindow::startSpecPacer() {
    if (!specPresent_) return;                     // before the SDR chain exists
    if (!specPacer_) {
        specPacer_ = new SpecPacerTimer(this);
        specPacer_->setTimerType(Qt::PreciseTimer);
        specPacer_->setSingleShot(true);
        connect(specPacer_, &SpecPacerTimer::timeout, this, [this] {
            // One frame per tick; beyond 3 queued (the display is 60 Hz, the
            // FFT 61; a late tick) the extras are CONSUMED in the same tick —
            // their data still reaches the averaging, waterfall and 3D rows,
            // they just share one repaint. Nothing is thrown away.
            std::vector<std::vector<float>> take;
            size_t left = 0;
            {
                std::lock_guard<std::mutex> lk(specQMux_);
                const size_t n = specQ_.empty() ? 0 : std::max<size_t>(1, specQ_.size() - 2);
                for (size_t i = 0; i < n && i < specQ_.size(); ++i)
                    take.push_back(std::move(specQ_[i]));
                specQ_.erase(specQ_.begin(), specQ_.begin() + qsizetype(take.size()));
                left = specQ_.size();
            }
            const double scale = std::clamp(1.0 - 0.12 * (double(left) - 2.0), 0.6, 1.25);
            setPacerInterval(spectrum_.framePeriodMs() * scale);
            specPacer_->start();
            for (auto& f : take) specPresent_(f);
        });
    }
    setPacerInterval(spectrum_.framePeriodMs());
    specPacer_->start();
}

// QChronoTimer (Qt 6.8+) takes the 16.384 ms frame period exactly; a plain
// QTimer (older Qt) rounds to whole ms and the queue steering absorbs it.
void MainWindow::setPacerInterval(double ms) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    specPacer_->setInterval(std::chrono::nanoseconds(qint64(ms * 1e6)));
#else
    specPacer_->setInterval(std::max(1, int(std::lround(ms))));
#endif
}
#endif  // HAVE_SDRPLAY

} // namespace ttc

// The AGC..auto-notch set of one receiver (the panel's RECEIVE controls).
// Hardware NB and the manual notch stay main-only: the radio answers
// ?RSNH as the main's, and the notch marker lives on the main's passband.
void ttc::MainWindow::queryRxControls(Rx rx) {
    radio_->queryAgc(rx);
    radio_->queryAgcThreshold(rx);
    radio_->queryAgcHang(rx);
    radio_->queryAgcDecay(rx);
    radio_->queryRfGain(rx);
    radio_->queryAttenuator(rx);
    radio_->queryPreamp(rx);
    radio_->queryDspLevels(rx);                      // NR / NB / AN (+ hw NB on main)
}

// Repaint the panel from one receiver's cache (the MAIN | SUB toggle).
void ttc::MainWindow::showRxControls(Rx rx) {
    const RxCtl& c = rxCtl_[rx == Rx::Main ? 0 : 1];
    if (c.agc)         panel_->showAgc(c.agc);
    if (c.thr >= 0)    panel_->showAgcThreshold(c.thr);
    if (c.hang >= 0)   panel_->showAgcHang(c.hang);
    if (c.decay >= 0)  panel_->showAgcDecay(c.decay);
    if (c.atten >= 0)  panel_->showAtten(c.atten);
    if (c.gain >= 0)   panel_->showRfGain(c.gain);
    if (c.pre >= 0)    panel_->showPreamp(c.pre);
    if (c.nr >= 0)     panel_->showNr(c.nr);
    if (c.nb >= 0)     panel_->showNb(c.nb);
    if (c.an >= 0)     panel_->showAutoNotch(c.an);
}
