// SPDX-License-Identifier: GPL-2.0-or-later
// The DISPLAY menu and panel, stored display settings, frequency markers.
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

void MainWindow::setupDisplayMenu() {
    // All toolbar dropdowns share the console's dark look — without this the
    // QMenu frame and plain actions render in the system (light) theme.

    // "DISPLAY" dropdown: Flex/KE9NS-style viewer settings (ref level, range,
    // averaging, waterfall speed, palette, fill, peak hold), applied live and
    // persisted. Sits in a QWidgetAction so the popup stays open while dragging.
    auto* dispBtn = new QToolButton(topStrip_);
    dispBtn->setText("DISPLAY ▾");
    dispBtn->setPopupMode(QToolButton::InstantPopup);
    dispBtn->setFocusPolicy(Qt::NoFocus);
    dispBtn->setStyleSheet(
        QString(kSideBtnStyle));
    auto* dispMenu = new QMenu(dispBtn);
    styleMenu(dispMenu);
    // No on/off of its own: lit while its menu is open.
    dispBtn->setCheckable(true);
    connect(dispMenu, &QMenu::aboutToShow, dispBtn, [dispBtn] { dispBtn->setChecked(true); });
    connect(dispMenu, &QMenu::aboutToHide, dispBtn, [dispBtn] { dispBtn->setChecked(false); });
    auto* dispPanel = new DisplayPanel(dispMenu);
    dispPanel_ = dispPanel;
    auto* dispAction = new QWidgetAction(dispMenu);
    dispAction->setDefaultWidget(dispPanel);
    dispMenu->addAction(dispAction);
    // Which buttons the sidebar shows (filled once the layout is built).
    auto* sideMenu = dispMenu->addMenu("Sidebar buttons");
    styleMenu(sideMenu);
    auto* sideAct = new QWidgetAction(sideMenu);
    sideAct->setDefaultWidget(dispPanel->sidebarPicker());
    sideMenu->addAction(sideAct);
    // One-click view switch, in both views: save ui/layout and restart
    // ourselves (same --wait-lock path as the radio switch, so the new
    // console takes the radio, SDR and ports only once this one let go).
    // Refused while transmitting.
    dispMenu->addSeparator();
    {
        const bool panel = layout_->isPanel();
        auto* viewAct = dispMenu->addAction(panel ? "Switch to Original view (restarts)"
                                                  : "Switch to Panel view (restarts)");
        viewAct->setToolTip(panel ? "Today's console layout. The console restarts in a few\n"
                                    "seconds on the same band and frequency."
                                  : "AetherSDR-style layout: sidebar boxes, BAND flyout.\n"
                                    "The console restarts in a few seconds on the same\n"
                                    "band and frequency.");
        connect(viewAct, &QAction::triggered, this, [this, panel] {
            if (radioTx_ || dvrTxPlayback_ || radeTxOn_) {
                statusBar()->showMessage("view switch: not while transmitting", 4000);
                return;
            }
            QSettings s;
            s.setValue(key::uiLayout, panel ? "classic" : "panel");
            s.sync();
            statusBar()->showMessage(QString("switching to the %1 view — restarting…")
                                         .arg(panel ? "Original" : "Panel"));
            QTimer::singleShot(300, this, [] {
                QStringList args = qApp->arguments().mid(1);
                if (!args.contains("--wait-lock")) args << "--wait-lock";
                qunsetenv("TTC_LAYOUT");           // the saved choice must win
                QProcess::startDetached(qApp->applicationFilePath(), args);
                qApp->quit();
            });
        });
    }
    // GPU panadapter + frame rate (the drawing's on the video card, so 60 fps
    // costs the CPU next to nothing; the CPU paint stays at 20).
    auto* gpuAct = dispMenu->addAction("GPU panadapter (video card draws it)");
    gpuAct->setCheckable(true);
    gpuAct->setChecked(pan_->gpuEnabled());
    gpuAct->setEnabled(PanadapterWidget::gpuAvailable());   // Qt < 6.7 builds: CPU only
    gpuAct->setToolTip("Waterfall, trace and fill on the video card (OpenGL); the labels\n"
                       "and scales redrawn only when they change. Off = the CPU paint.\n"
                       "Falls back to the CPU paint by itself if the GPU can't start.");
    // 3D stacked traces (GPU only): the recent sweeps in perspective over
    // the spectrum area, AetherSDR's 3D view. Off = the flat trace.
    auto* act3d = dispMenu->addAction("3D stacked traces (GPU)");
    act3d->setCheckable(true);
    act3d->setChecked(QSettings().value(key::displayPan3d, false).toBool());
    act3d->setToolTip("The last few seconds of spectrum stacked in perspective, newest\n"
                      "in front, scrolling back. Uses the PALETTE (or the heat colours\n"
                      "with TRACE = Heat map). Needs the GPU panadapter.");
    pan_->set3D(act3d->isChecked());
    act3d->setEnabled(pan_->gpuEnabled());
    connect(act3d, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(key::displayPan3d, on);
        pan_->set3D(on);
    });
    QMenu* fpsMenu = dispMenu->addMenu("Frame rate");
    auto* fpsGroup = new QActionGroup(fpsMenu);
    const int fpsNow = std::clamp(QSettings().value(key::displayPanFps, 20).toInt(), 20, 60);
    for (int f : {20, 30, 60}) {
        QAction* a = fpsMenu->addAction(QString("%1 fps").arg(f));
        a->setCheckable(true);
        a->setData(f);
        a->setChecked(f == fpsNow);
        fpsGroup->addAction(a);
    }
    const auto applyFps = [this, fpsMenu, act3d](int f) {
        if (!pan_->gpuEnabled()) f = 20;           // the CPU paint can't afford more
#ifdef HAVE_SDRPLAY
        spectrum_.setFrameRateHz(f);
        startSpecPacer();
#endif
        pan_->setFrameRate(f);
        fpsMenu->setEnabled(pan_->gpuEnabled());
        act3d->setEnabled(pan_->gpuEnabled());
    };
    connect(fpsGroup, &QActionGroup::triggered, this, [applyFps](QAction* a) {
        QSettings().setValue(key::displayPanFps, a->data().toInt());
        applyFps(a->data().toInt());
    });
    connect(gpuAct, &QAction::toggled, this, [this, applyFps](bool on) {
        QSettings().setValue(key::displayGpuPan, on);
        pan_->setGpuEnabled(on);
        applyFps(QSettings().value(key::displayPanFps, 20).toInt());
        statusBar()->showMessage(on ? "GPU panadapter on" : "GPU panadapter off — CPU paint", 4000);
    });
    connect(pan_, &PanadapterWidget::gpuFellBack, this, [this, gpuAct, applyFps] {
        const QSignalBlocker b(gpuAct);
        gpuAct->setChecked(false);
        applyFps(20);
        statusBar()->showMessage("GPU panadapter couldn't start — using the CPU paint", 8000);
    });
    applyFps(fpsNow);
    dispBtn->setMenu(dispMenu);
    layout_->menuRow()->addSpacing(8);
    layout_->menuRow()->addWidget(dispBtn);
}

void MainWindow::setupDisplaySettings(const QString& stationCall) {
    auto saveDisplay = [](const DisplaySettings& d) {
        QSettings s;
        s.setValue(key::displayRefDb,   d.refDb);
        s.setValue(key::displayRangeDb, d.rangeDb);
        s.setValue(key::displayPalette, d.palette);
        s.setValue(key::displayAvg,     d.avgFrames);
        s.setValue(key::displayWfSpeed, d.wfSpeed);
        s.setValue(key::displayFill,    d.fillTrace);
        s.setValue(key::displayPeak,    d.peakHold);
        s.setValue(key::displaySplit,   d.split);
        s.setValue(key::displayBackground, d.background);
        s.setValue(key::displayMapDay,     d.mapDay);
        s.setValue(key::displayMapNight,   d.mapNight);
        s.setValue(key::displayGrid,       d.showGrid);
        s.setValue(key::displayCallsign,   d.showCall);
        s.setValue(key::displaySolar,      d.showSolar);
        s.setValue(key::displayVoacap,     d.showVoacap);
        s.setValue(key::displayBandplan,   d.showBandPlan);
        s.setValue(key::displayPrivileges, d.showPrivileges);
        s.setValue(key::displayTrace,      d.traceColor);
        s.setValue(key::displayTraceStyle, d.traceStyle);
        s.setValue(key::displayLineWidth,  d.lineWidth);
        s.setValue(key::displayFftSmooth,  d.smoothPx);
        s.setValue(key::displayDecombHz,   d.decombHz);
        s.setValue(key::displayDssFloor,   d.dssFloor);
        s.setValue(key::displayDssGain,    d.dssGain);
        s.setValue(key::displayDssSpan,    d.dssSpan);
        s.setValue(key::displayDssShadow,  d.dssShadow);
        s.setValue(key::displayBigVfo,     d.bigVfo);
        s.setValue(key::displayClock,      d.showClock);
        s.setValue(key::displayWfTime,     d.showWfTime);
        s.setValue(key::displayCursor,     d.showCursor);
        s.setValue(key::displayWfRef,      d.wfRefDb);
        s.setValue(key::displayCwZap,      d.cwZap);
    };
    // Station callsign: drives the watermark and defaults the cluster login.
    // Editable in the DISPLAY panel (CALL field), persisted immediately.
    // A fresh install has no callsign (none is built in): say so once the
    // window is up. The cluster, FreeDV/PSK reporting, RADE and ARDOP all
    // refuse to go out without one.
    if (stationCall.trimmed().isEmpty())
        QTimer::singleShot(1500, this, [this] {
            statusBar()->showMessage("No station callsign yet — set it in Setup → Station "
                                     "(the cluster, reporting and digital TX wait for it)", 30000);
        });
    dispPanel_->setCallsign(stationCall);
    pan_->setCallsign(stationCall);
    // Station grid square -> QTH for the compass rose; cty.dat places DX
    // calls for the bearing pointer (no grid set = no QTH yet).
    cty_.load();
    {
        QSettings s;
        const QString grid = s.value(key::stationGrid, "").toString();
        dispPanel_->setGrid(grid);
        double la, lo;
        if (CtyLookup::gridToLatLon(grid, la, lo)) {
            pan_->setQth(la, lo);
            rose_->setQth(la, lo);
        }
    }
    connect(dispPanel_, &DisplayPanel::gridChanged, this, [this](const QString& g) {
        QSettings().setValue(key::stationGrid, g);
        double la, lo;
        if (CtyLookup::gridToLatLon(g, la, lo)) {
            pan_->setQth(la, lo);
            rose_->setQth(la, lo);
            statusBar()->showMessage(QString("QTH grid %1 (%2, %3)")
                                         .arg(g).arg(la, 0, 'f', 1).arg(lo, 0, 'f', 1));
        }
    });
    // US 60 m allocation per FCC 25-60, effective 2026-02-13 (KE9NS-style
    // zone boxes): contiguous 5351.5-5366.5 kHz at 15 W EIRP / 2.8 kHz max
    // bandwidth / any compliant mode, plus the four retained USB channels
    // (2.8 kHz wide, 100 W ERP, USB/CW/digital). Old channel 3 (5358.5) is
    // gone as a channel — it sits inside the band at the lower power limit.
    pan_->setBandZones({
        {5330600, 5333400, "60m CH1 100W"},
        {5346600, 5349400, "60m CH2 100W"},
        {5351500, 5366500, "60m 5351.5-5366.5 · 15W EIRP · ≤2.8k"},
        {5371600, 5374400, "60m CH4 100W"},
        {5403600, 5406400, "60m CH5 100W"},
    });
    connect(dispPanel_, &DisplayPanel::callsignChanged, this,
            [this](const QString& call) {
                QSettings().setValue(key::stationCallsign, call);
                pan_->setCallsign(call);
            });
    {   // restore persisted display settings before first paint
        QSettings s;
        DisplaySettings d;
        d.refDb     = s.value(key::displayRefDb,   d.refDb).toFloat();
        d.rangeDb   = s.value(key::displayRangeDb, d.rangeDb).toFloat();
        d.palette   = s.value(key::displayPalette, d.palette).toInt();
        d.avgFrames = s.value(key::displayAvg,     d.avgFrames).toInt();
        d.wfSpeed   = s.value(key::displayWfSpeed, d.wfSpeed).toInt();
        d.fillTrace = s.value(key::displayFill,    d.fillTrace).toBool();
        d.peakHold  = s.value(key::displayPeak,    d.peakHold).toBool();
        d.split     = s.value(key::displaySplit,   d.split).toFloat();
        d.background = s.value(key::displayBackground, d.background).toInt();
        d.mapDay     = s.value(key::displayMapDay,     d.mapDay).toInt();
        d.mapNight   = s.value(key::displayMapNight,   d.mapNight).toInt();
        d.showGrid   = s.value(key::displayGrid,       d.showGrid).toBool();
        d.showCall   = s.value(key::displayCallsign,   d.showCall).toBool();
        d.showSolar  = s.value(key::displaySolar,      d.showSolar).toBool();
        d.showVoacap = s.value(key::displayVoacap,     d.showVoacap).toBool();
        d.showBandPlan = s.value(key::displayBandplan, d.showBandPlan).toBool();
        d.showPrivileges = s.value(key::displayPrivileges, d.showPrivileges).toBool();
        d.traceColor = s.value(key::displayTrace,      d.traceColor).toInt();
        d.traceStyle = s.value(key::displayTraceStyle, d.traceStyle).toInt();
        d.lineWidth  = s.value(key::displayLineWidth,  d.lineWidth).toFloat();
        d.smoothPx   = s.value(key::displayFftSmooth,  d.smoothPx).toInt();
        d.decombHz   = s.value(key::displayDecombHz,   d.decombHz).toInt();
        d.dssFloor   = s.value(key::displayDssFloor,   d.dssFloor).toInt();
        d.dssGain    = s.value(key::displayDssGain,    d.dssGain).toInt();
        d.dssSpan    = s.value(key::displayDssSpan,    d.dssSpan).toInt();
        d.dssShadow  = s.value(key::displayDssShadow,  d.dssShadow).toBool();
        d.bigVfo     = s.value(key::displayBigVfo,     d.bigVfo).toBool();
        d.showClock  = s.value(key::displayClock,      d.showClock).toBool();
        d.showWfTime = s.value(key::displayWfTime,     d.showWfTime).toBool();
        d.showCursor = s.value(key::displayCursor,     d.showCursor).toBool();
        // default: locked to the spectrum ref until first dragged apart
        d.wfRefDb    = s.value(key::displayWfRef,      d.refDb).toFloat();
        d.cwZap      = s.value(key::displayCwZap,      d.cwZap).toBool();
        cwZap_       = d.cwZap;
        dispPanel_->setSettings(d);
        pan_->setDisplaySettings(d);
        freqDisp_->setLargeDigits(d.bigVfo);
        freqDispB_->setLargeDigits(d.bigVfo);
        panel_->setClockVisible(d.showClock);
        lightning_.setEnabled(d.showClock);
        // The "Solar data panel" toggle governs the solar DISPLAY (corner
        // panel + map sun marker) — but the NOAA poller feeds VOACAP's SSN
        // too, so it runs when EITHER consumer wants it. solar=false with
        // voacap=true silently starved the forecast for an entire session
        // (live-found: 20 m, band wide open, not one contour).
        solarClient_.setEnabled(d.showSolar || d.showVoacap);
        voacapEnabled_ = d.showVoacap;
    }
    setupWeatherUi();
    connect(&solarClient_, &SolarClient::updated, this, [this] {
        const SolarData sd = solarClient_.data();
        pan_->setSolarInfo(sd.sfi, sd.aIdx, sd.kIdx, sd.ssn, sd.xray);
        solarBox_->setInfo(sd.sfi, sd.aIdx, sd.kIdx, sd.ssn, sd.xray);
        maybeRunVoacap();                          // fresh SSN -> forecast
    });
    connect(&voacap_, &Voacap::ready, this,
            [this](const QVector<PanadapterWidget::PropContour>& c,
                   const QString& legend) {
                pan_->setPropForecast(c, legend);
            });
    // Slow re-check: the key (band+hour+SSN) makes reruns free unless the
    // UTC hour rolled or conditions moved.
    voacapTimer_ = new QTimer(this);
    voacapTimer_->setInterval(10 * 60 * 1000);
    connect(voacapTimer_, &QTimer::timeout, this, &MainWindow::maybeRunVoacap);
    voacapTimer_->start();
    connect(dispPanel_, &DisplayPanel::settingsChanged, this,
            [this, saveDisplay](const DisplaySettings& d) {
                pan_->setDisplaySettings(d);
                freqDisp_->setLargeDigits(d.bigVfo);
                freqDispB_->setLargeDigits(d.bigVfo);
                panel_->setClockVisible(d.showClock);
                lightning_.setEnabled(d.showClock);
                voacapEnabled_ = d.showVoacap;
                solarClient_.setEnabled(d.showSolar || d.showVoacap);
                layout_->setSideBoxVisible("solar", d.showSolar);
                maybeRunVoacap();
                cwZap_ = d.cwZap;
                saveDisplay(d);
            });
    // In-widget edits (dB-axis drag/wheel, divider drag) flow back the other
    // way: persist them and keep the DISPLAY panel's sliders in sync.
    connect(pan_, &PanadapterWidget::displaySettingsEdited, this,
            [this, saveDisplay](const DisplaySettings& d) {
                dispPanel_->setSettings(d);
                saveDisplay(d);
                // In-widget edits are easy to make without noticing — say so.
                statusBar()->showMessage(
                    QString("display: REF %1 dB  RANGE %2 dB  WF REF %3 dB")
                        .arg(d.refDb, 0, 'f', 0).arg(d.rangeDb, 0, 'f', 0)
                        .arg(d.wfRefDb, 0, 'f', 0));
            });

    // Hover-cursor zap preview: paint asks where a CW-zap click would
    // land; INT_MIN = zap not applicable (wrong mode / feature off).
    pan_->setSnapPreview([this](int offHz) {
        if (!cwZap_ || (rigMode_ != Mode::CWU && rigMode_ != Mode::CWL))
            return INT_MIN;
        return snapToCwPeak(offHz, 150);
    });
}

void MainWindow::setupMarkers() {
    // Pinned frequency markers: Shift+right-click on the panadapter toggles
    // one (label prompt on create). The list lives in QSettings as
    // "hz|label" strings and survives restarts — that permanence is what
    // separates a marker from a spot.
    {
        QVector<FreqMarker> mk;
        for (const QString& e :
             QSettings().value(key::panadapterMarkers).toStringList()) {
            const int bar = e.indexOf('|');
            FreqMarker m;
            m.hz = e.left(bar < 0 ? e.size() : bar).toLongLong();
            if (bar >= 0) m.label = e.mid(bar + 1);
            if (m.hz > 0) mk.append(m);
        }
        markers_ = mk;
        pan_->setMarkers(markers_);
    }
    connect(pan_, &PanadapterWidget::markerToggleRequested, this,
            [this](qint64 hz) {
                // Near an existing marker (a few pixels at the current
                // zoom) = remove it; otherwise create one here.
                const qint64 tol =
                    std::max<qint64>(300, pan_->viewSpanHz() / 250);
                for (int i = 0; i < markers_.size(); ++i) {
                    if (std::llabs(markers_[i].hz - hz) <= tol) {
                        statusBar()->showMessage(
                            QString("marker removed: %1 kHz")
                                .arg(markers_[i].hz / 1000.0, 0, 'f', 1));
                        markers_.removeAt(i);
                        saveMarkers();
                        return;
                    }
                }
                bool ok = false;
                const QString label = QInputDialog::getText(
                    this, "Pin frequency marker",
                    QString("Label for %1 kHz (empty shows the frequency):")
                        .arg(hz / 1000.0, 0, 'f', 1),
                    QLineEdit::Normal, QString(), &ok);
                if (!ok) return;                   // canceled: no marker
                markers_.append({hz, label.trimmed()});
                saveMarkers();
            });
}

} // namespace ttc
