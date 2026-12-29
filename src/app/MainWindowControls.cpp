// SPDX-License-Identifier: GPL-2.0-or-later
// Receive and tuning: panadapter clicks and drags, VFOs, modes, bands, filters,
// notch, and the radio reports that keep those controls in step.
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

void MainWindow::setupAudio() {
    // AUDIO: the Orion's output routing (*UC, one VFO per ear for split
    // pileups) + TX monitor, a sidebar box since 2026-10-18 (its button is
    // the box toggle). The voice keyer EQ got its own EQ button; Winlink
    // moved to the bottom of SDR ▾.
    audioPanel_ = new AudioPanel(this);
    setupEqUi();
    setupSpeakerUi();
    setupWsjtxUi();
    qApp->installEventFilter(this);          // keyboard PTT (Right Ctrl / Pause)

    // Per-VFO volume + mute (the rows under the readouts). Sliding a muted
    // receiver's volume implicitly unmutes it; mute remembers the level.
    for (int i = 0; i < 2; ++i) {
        const Rx rx = i == 0 ? Rx::Main : Rx::Sub;
        volTx_[i] = new QTimer(this);
        volTx_[i]->setSingleShot(true);
        volTx_[i]->setInterval(60);
        connect(volTx_[i], &QTimer::timeout, this,
                [this, i, rx] { radio_->setAfVolume(rx, pendVol_[i]); });
        connect(volSl_[i], &QSlider::valueChanged, this, [this, i, rx](int v) {
            volLbl_[i]->setText(QString::number(v));
            vol_[i] = v;
            if (muted_[i]) {                        // touch = unmute
                muted_[i] = false;
                const QSignalBlocker b(muteBtn_[i]);
                muteBtn_[i]->setChecked(false);
            }
            pendVol_[i] = v;
            volTx_[i]->start();
            statusBar()->showMessage(QString("volume %1 -> %2")
                                         .arg(i == 0 ? "A" : "B").arg(v));
        });
        connect(muteBtn_[i], &QToolButton::toggled, this, [this, i, rx](bool on) {
            muted_[i] = on;
            if (on) {
                preMute_[i] = vol_[i];
                radio_->setAfVolume(rx, 0);
            } else {
                radio_->setAfVolume(rx, preMute_[i]);
                vol_[i] = preMute_[i];
                const QSignalBlocker b(volSl_[i]);
                volSl_[i]->setValue(preMute_[i]);
                volLbl_[i]->setText(QString::number(preMute_[i]));
            }
            statusBar()->showMessage(QString("VFO %1 audio %2")
                                         .arg(i == 0 ? "A" : "B")
                                         .arg(on ? "MUTED" : "unmuted"));
        });
    }
    connect(audioPanel_, &AudioPanel::routingEdited, this,
            [this](char l, char r, char s) {
                radio_->setAudioRouting(l, r, s);
                statusBar()->showMessage(
                    QString("audio: phones L=%1 R=%2  speaker=%3").arg(l).arg(r).arg(s));
            });
    connect(radio_, &RadioController::audioRoutingReported, this,
            [this](char l, char r, char s) {
                audioRoute_[0] = l; audioRoute_[1] = r; audioRoute_[2] = s;
                audioPanel_->showRouting(l, r, s);
            });
}

void MainWindow::setupPanTuning() {
    auto* zoom = zoomBlock_->slider();
    connect(pan_, &PanadapterWidget::tuneRequested,    this, &MainWindow::onTuneRequested);
    connect(pan_, &PanadapterWidget::passbandEditBegan, this, [this](int lo, int hi) {
        anchorLoHz_ = lo;  anchorHiHz_ = hi;       // where the overlay was grabbed
        anchorBwHz_ = rigBwHz_;                    // radio's real state, from polling
        anchorPbtHz_ = rigPbtHz_;
        sinceFilterEdit_.restart();
    });
    connect(pan_, &PanadapterWidget::passbandChanged,  this, &MainWindow::onPassbandChanged);
    connect(pan_, &PanadapterWidget::viewSpanChanged,  this,
            [this, zoom](int spanHz) {
        statusBar()->showMessage(QString("zoom -> span %1 kHz").arg(spanHz / 1000.0, 0, 'f', 1));
        // Zoom-out terminal state: at or past the band's width, land on
        // the band overview (see the zoom slider's handler — same rule,
        // same reason). Zooming IN while the overview is up remains the
        // deliberate way out: drop the frame and land at the chosen span,
        // classic LO (exitBandFrame re-applies the span after
        // normalizing).
        if (qEnvironmentVariableIsSet("TTC_TRACE"))
            fprintf(stderr, "[view] spanChanged %d frameC=%llu frameSpan=%d\n",
                    spanHz, (unsigned long long)frameCenterHz_, frameSpanHz_);
        if (zoomToBandFrame(spanHz)) {
            const QSignalBlocker b(zoom);      // overview = fully out: knob
            zoom->setValue(0);                 // parks full-left (see slider)
            return;
        }
        if (frameCenterHz_ != 0 && spanHz != frameSpanHz_)
            exitBandFrame(spanHz);
    });
    // Wheel tuning, step auto-set by mode: SSB/AM/FM 100 Hz per notch (10 Hz
    // with Shift), CW 10 Hz (1 Hz with Shift) — matching how tight each mode
    // actually tunes. SAM uses the CW steps for the carrier zero-beat.
    // Ctrl+wheel still zooms; the wheel follows whichever VFO was tuned last
    // (right-click/drag on B hands it to B; any A tune takes it back).
    const auto wheelUnit = [this](bool fine) {
        const bool tight = samActive_
                        || rigMode_ == Mode::CWU || rigMode_ == Mode::CWL;
        return tight ? (fine ? 1 : 10) : (fine ? 10 : 100);
    };
    connect(pan_, &PanadapterWidget::tuneStepRequested, this,
            [this, wheelUnit](int steps, bool fine) {
        // exact: wheel steps are deliberate nudges — never zap-snap them.
        onTuneRequested(steps * wheelUnit(fine), true);
    });
    connect(pan_, &PanadapterWidget::vfoBStepRequested, this,
            [this, wheelUnit](int steps, bool fine) {
        if (vfoLockB_) { statusBar()->showMessage("VFO B is LOCKED"); return; }
        vfoBHz_ = static_cast<uint64_t>(
            static_cast<qint64>(vfoBHz_) + steps * wheelUnit(fine));
        freqDispB_->setFrequency(vfoBHz_);
        sinceVfoBEdit_.restart();
        pushVfoB();
        pendBHz_ = vfoBHz_;                        // coalesce like B drags
        bfDirty_ = true;
        if (!bfTx_->isActive()) bfTx_->start();
        statusBar()->showMessage(QString("VFO B -> %1 MHz%2")
                                     .arg(vfoBHz_ / 1e6, 0, 'f', 6)
                                     .arg(txVfo_ == 'B' ? "  (TX)" : ""));
    });

    // Coalesce drag-to-filter writes: the Orion's UART services on a ~100 ms cycle,
    // so raw mouse-move rates (100+ cmd pairs/sec) would flood it. Send only the
    // latest edges, at most ~25x/sec, trailing edge included.
    filterTx_ = new QTimer(this);
    filterTx_->setSingleShot(true);
    filterTx_->setInterval(40);
    connect(filterTx_, &QTimer::timeout, this, &MainWindow::sendPendingFilter);
    notchTx_ = new QTimer(this);
    notchTx_->setSingleShot(true);
    notchTx_->setInterval(40);
    connect(notchTx_, &QTimer::timeout, this, &MainWindow::sendPendingNotch);
}

void MainWindow::setupModeReports() {
    // Radio state -> mode-sided passband overlay (LSB hangs below the carrier).
    connect(radio_, &RadioController::modeReported, this, [this](Rx rx, Mode m) {
        if (rx == Rx::Sub) { subMode_ = m; return; }
        // Believe a polled mode CHANGE only when two consecutive reports
        // agree — a single torn read must not repaint the panel, restamp
        // the band register, or flip the passband overlay.
        if (m != rigMode_ && m != pendingPolledMode_) {
            pendingPolledMode_ = m;
            return;
        }
        pendingPolledMode_ = m;
        rigctld_.cacheMode(m);                      // clients always see true mode
        if (samActive_ && m == samEngine_)          // SAM's engine reporting in:
            panel_->clearModeSelection();           // keep SAM as the lit mode
        else
            panel_->showMode(m);                    // sidebar mirrors the front panel
        if (m != rigMode_) {
            rigMode_ = m;
            refreshPassbandOverlay();
            refreshNotchOverlay();                  // marker side flips with sideband
            if (bandStamp_) bandStamp_->start();    // keep the stack register current
            if (samActive_ && m != samEngine_) {    // front panel left SAM's mode
                samActive_ = false;
                panel_->showSam(false);
                panel_->setSamLabel("SAM");
            }
        }
    });
}

void MainWindow::setupNotch() {
    // Manual notch / SAF: drag the marker to move it, wheel over it for width,
    // sidebar buttons to engage. One DSP engine in the radio — NOTCH rejects
    // the band, SAF peaks it — sharing center/width. Live-verified: *R.NS1
    // engages SAF (NM then reads 1 too), *R.NM1 steals the engine back to
    // notch (NS drops to 0), *R.NS0 shuts the whole engine down.
    connect(pan_, &PanadapterWidget::notchDragged, this, [this](int rfOffsetHz) {
        const int audio = std::clamp(pbtRfSign(rigMode_) * rfOffsetHz, 20, 4000);
        notchCenter_ = audio;
        sinceNotchEdit_.restart();
        syncNotchUi();
        notchDirty_ = true;
        pendNotchHz_ = audio;
        if (!notchTx_->isActive()) notchTx_->start();  // coalesce like the filter drag
    });
    connect(pan_, &PanadapterWidget::notchWidthAdjustRequested, this, [this](int steps) {
        notchWidth_ = std::clamp(notchWidth_ + steps * 10, 10, 300);
        radio_->setNotchWidth(Rx::Main, notchWidth_);
        sinceNotchEdit_.restart();
        syncNotchUi();
        statusBar()->showMessage(QString("%1 width -> %2 Hz")
                                     .arg(safOn_ ? "SAF" : "notch").arg(notchWidth_));
    });
    connect(panel_, &ControlPanel::notchToggled, this, [this](bool on) {
        radio_->setNotchEngaged(Rx::Main, on);
        notchOn_ = on;
        safOn_ = false;                            // NM either steals or stops the engine
        sinceNotchEdit_.restart();
        syncNotchUi();
    });
    connect(panel_, &ControlPanel::safToggled, this, [this](bool on) {
        radio_->setSaf(Rx::Main, on);
        safOn_ = on;
        notchOn_ = on;                             // NS1 -> NM reads 1; NS0 kills both
        sinceNotchEdit_.restart();
        syncNotchUi();
        statusBar()->showMessage(on ? "SAF: peaking the marked band"
                                    : "SAF off");
    });
    connect(panel_, &ControlPanel::hwNbToggled, this,
            [this](bool on) { radio_->setHardwareNb(Rx::Main, on); });
    connect(radio_, &RadioController::notchCenterReported, this, [this](Rx rx, int hz) {
        if (rx != Rx::Main) return;
        if (sinceNotchEdit_.isValid() && sinceNotchEdit_.elapsed() < 2000) return;
        notchCenter_ = hz;
        syncNotchUi();
    });
    connect(radio_, &RadioController::notchWidthReported, this, [this](Rx rx, int hz) {
        if (rx != Rx::Main) return;
        if (sinceNotchEdit_.isValid() && sinceNotchEdit_.elapsed() < 2000) return;
        notchWidth_ = hz;
        syncNotchUi();
    });
    connect(radio_, &RadioController::notchEngagedReported, this, [this](Rx rx, bool on) {
        if (rx != Rx::Main) return;
        if (sinceNotchEdit_.isValid() && sinceNotchEdit_.elapsed() < 2000) return;
        notchOn_ = on;
        if (!on) safOn_ = false;                   // engine off implies SAF off
        syncNotchUi();
    });
    connect(radio_, &RadioController::safReported, this, [this](Rx rx, bool on) {
        if (rx != Rx::Main) return;
        if (sinceNotchEdit_.isValid() && sinceNotchEdit_.elapsed() < 2000) return;
        safOn_ = on;
        if (on) notchOn_ = true;                   // SAF active = engine engaged
        syncNotchUi();
    });
    connect(radio_, &RadioController::hardwareNbReported, this, [this](Rx rx, bool on) {
        if (rx == Rx::Main) panel_->showHwNb(on);
    });
}

void MainWindow::setupReceiveReports() {
    // Reports from either receiver land in its cache; the panel shows
    // whichever one the MAIN | SUB toggle points at.
    connect(radio_, &RadioController::agcReported, this, [this](Rx rx, char a) {
        rxCtl_[rx == Rx::Main ? 0 : 1].agc = a;
        if (rx == rxTarget_) panel_->showAgc(a);
    });
    connect(radio_, &RadioController::rfGainReported, this, [this](Rx rx, int g) {
        rxCtl_[rx == Rx::Main ? 0 : 1].gain = g;
        if (rx == rxTarget_) panel_->showRfGain(g);
    });
    connect(radio_, &RadioController::attenReported, this, [this](Rx rx, int s) {
        rxCtl_[rx == Rx::Main ? 0 : 1].atten = s;
        if (rx == rxTarget_) panel_->showAtten(s);
    });
    connect(radio_, &RadioController::preampReported, this, [this](Rx rx, bool on) {
        rxCtl_[rx == Rx::Main ? 0 : 1].pre = on;
        if (rx == rxTarget_) panel_->showPreamp(on);
    });
    connect(radio_, &RadioController::nrReported, this, [this](Rx rx, int l) {
        rxCtl_[rx == Rx::Main ? 0 : 1].nr = l;
        if (rx == rxTarget_) panel_->showNr(l);
    });
    connect(radio_, &RadioController::nbReported, this, [this](Rx rx, int l) {
        rxCtl_[rx == Rx::Main ? 0 : 1].nb = l;
        if (rx == rxTarget_) panel_->showNb(l);
    });
    connect(radio_, &RadioController::autoNotchReported, this, [this](Rx rx, int l) {
        rxCtl_[rx == Rx::Main ? 0 : 1].an = l;
        if (rx == rxTarget_) panel_->showAutoNotch(l);
    });
}

void MainWindow::setupModeButtons() {
    // Control surface -> radio. Sets are fire-and-forget; polling confirms.
    connect(panel_, &ControlPanel::modeSelected, this, [this](Mode m) {
        if (fdvMode_ && (m == Mode::USB || m == Mode::LSB)) {
            // In FreeDV the sideband buttons just flip the sideband (some
            // station is on the other one) — FreeDV stays on.
            fdvSb_ = m;
            applyMode(m);
            panel_->clearModeSelection();
            statusBar()->showMessage(QString("FreeDV on %1").arg(m == Mode::LSB ? "LSB" : "USB"), 4000);
            return;
        }
        if (rttyMode_ && (m == Mode::USB || m == Mode::LSB)) {
            // In RTTY the sideband buttons flip the sideband (a station
            // on the wrong one reads reversed) — RTTY stays on.
            rttySb_ = m;
            applyMode(m);
            panel_->clearModeSelection();
            statusBar()->showMessage(QString("RTTY on %1").arg(m == Mode::LSB ? "LSB" : "USB"), 4000);
            return;
        }
        if (rttyMode_) setRttyMode(false, /*keepMode*/ true);  // any other mode ends RTTY
        if (fdvMode_) setFdvMode(false, /*keepMode*/ true);   // any other mode ends FreeDV
        if (samActive_) {                          // picking a real mode ends SAM
            samActive_ = false;
            panel_->showSam(false);
            panel_->setSamLabel("SAM");
        }
        applyMode(m);
        panel_->showMode(m);
    });

    connect(panel_, &ControlPanel::rttyToggled, this,
            [this](bool on) { setRttyMode(on); });

    // SAM (ECSS): the Orion has no true sync-AM, so receive the
    // AM signal in USB with the carrier zero-beaten instead. Engaging swaps
    // to USB + a wide filter; the panadapter wheel drops to 10 Hz (1 Hz with
    // Shift) for the careful zero-beat. Off restores the previous mode/filter.
    // Click cycle: off -> SAM-U -> SAM-L -> off. The sideband flip is the
    // real sync-AM listener's move — pick whichever side dodges the QRM.
    const auto samFilter = [this] {
        QTimer::singleShot(450, this, [this] {     // after the mode switch settles
            radio_->setBandwidthHz(Rx::Main, 4000); // AM-width audio
            radio_->setPbtHz(Rx::Main, 0);
        });
    };
    connect(panel_, &ControlPanel::fdvToggled, this, [this](bool on) { setFdvMode(on); });
    connect(panel_, &ControlPanel::samToggled, this, [this, samFilter](bool on) {
        if (on && fdvMode_) setFdvMode(false, true);
        if (on) {                                  // engage, upper sideband first
            samActive_ = true;
            samEngine_ = Mode::USB;
            preSamMode_ = rigMode_;
            preSamBw_   = rigBwHz_;
            applyMode(Mode::USB);                  // the ECSS engine, not the face
            panel_->clearModeSelection();          // SAM alone stays lit
            panel_->setSamLabel("SAM-U");
            samFilter();
            statusBar()->showMessage(
                "SAM (upper): zero-beat the carrier — wheel 10 Hz, Shift 1 Hz");
        } else if (samActive_ && samEngine_ == Mode::USB) {
            samEngine_ = Mode::LSB;                // second click: flip sideband
            panel_->showSam(true);                 // stay lit
            panel_->setSamLabel("SAM-L");
            applyMode(Mode::LSB);
            panel_->clearModeSelection();
            samFilter();                           // mode change recalls per-mode filter
            statusBar()->showMessage("SAM (lower sideband)");
        } else {                                   // third click: off
            samActive_ = false;
            panel_->setSamLabel("SAM");
            applyMode(preSamMode_);
            panel_->showMode(preSamMode_);
            QTimer::singleShot(450, this, [this] {
                radio_->setBandwidthHz(Rx::Main, preSamBw_);
            });
            statusBar()->showMessage("SAM off — previous mode restored");
        }
    });
}

void MainWindow::setupBandButtons() {
    // Band buttons with Orion-style stack registers: a fresh band recalls its
    // last-used register; clicking the active band again cycles A->B->C->D.
    connect(panel_, &ControlPanel::bandSelected, this, [this](int idx) {
        if (idx < 0 || idx >= kBandCount) return;
        if (is60m(idx)) {
            // Channelized + locked: cycle CH1..CH5 from the hard-coded table.
            // Only "which channel was last used" persists, never the values.
            const int ch = (idx == lastBandPress_)
                ? (curReg_ + 1) % kChan60Count
                : std::clamp(QSettings().value(key::band60Chan, 2).toInt(),
                             0, kChan60Count - 1);
            saveBandMemory();                       // stash the outgoing band
            recall60m(ch);
            frameBand(kBands[idx].loHz, kBands[idx].hiHz);   // overview landing
            lastBandPress_ = idx;
            return;
        }
        QSettings s;
        int reg;
        // Cycle A->B->C->D on repeated presses of the SAME button. Keyed off the
        // last button pressed (syncBandRegister clears it when the dial moves to
        // another band under us, so a stale press can't trigger a bogus cycle).
        if (idx == lastBandPress_) {
            reg = (curReg_ + 1) % kStackCount;      // same button again: next reg
        } else {
            reg = s.value(QString(key::bandReg).arg(kBands[idx].label), 0).toInt();
            reg = std::clamp(reg, 0, kStackCount - 1);
        }
        saveBandMemory();                           // stash the outgoing register
        recallStack(idx, reg);
        frameBand(kBands[idx].loHz, kBands[idx].hiHz);       // overview landing
        lastBandPress_ = idx;                       // after recall (sync resets it)
    });

    // The Orion's CAT set has no way to read its internal band-stack registers,
    // so the console mirrors them instead: shortly after ANY dial/mode/filter
    // change settles (front-panel knob or band button, WSJT-X, click-to-tune),
    // stamp the state into the active register for that band. Our band buttons
    // then return to the same spot the radio's own band button would.
    bandStamp_ = new QTimer(this);
    bandStamp_->setSingleShot(true);
    bandStamp_->setInterval(1500);
    connect(bandStamp_, &QTimer::timeout, this, &MainWindow::saveBandMemory);
}

void MainWindow::applyVfoColors() {
    freqDisp_->setAccent(txVfo_ == 'B' ? kVfoRxGreen : kVfoTxRed);
    freqDisp_->setTxRole(txVfo_ != 'B');
    freqDispB_->setAccent(txVfo_ == 'B' ? kVfoTxRed : kVfoRxGreen);
    freqDispB_->setTxRole(txVfo_ == 'B');
    // Split reads faster as a word than as a color swap mid-pileup.
    freqDispB_->setBadge(txVfo_ == 'B' ? QStringLiteral("SPLIT") : QString());
}

void MainWindow::setupVfos() {
    // Frequency readout edits (digit wheel/click or type-in) tune the radio.
    connect(freqDisp_, &FrequencyDisplay::frequencyEdited, this,
            [this](uint64_t hz) { tuneAbsolute(hz); });
    // VFO B goes straight to the sub receiver's dial (*BF); the panadapter
    // stays on VFO A, whose IQ tap feeds it.
    connect(freqDispB_, &FrequencyDisplay::frequencyEdited, this,
            [this](uint64_t hz) {
                radio_->setFrequencyHz(Rx::Sub, hz);
                vfoBHz_ = hz;
                pushVfoB();
                sinceVfoBEdit_.restart();           // poll echo may still be stale
                statusBar()->showMessage(
                    QString("VFO B -> %1 MHz").arg(hz / 1e6, 0, 'f', 6));
            });
    pushVfoB();                                     // marker live from the start

    // Routing matrices + A/B dial transfers (the Orion front panel's VFO and
    // antenna button groups, driven over *KV / *KA).
    connect(routing_, &RoutingPanel::vfoAssignmentEdited, this,
            [this](char m, char s, char t) {
                // Snapshot BEFORE the radio call: the Omni driver confirms
                // its split flag by emitting vfoAssignmentReported
                // synchronously inside setVfoAssignment, and that handler
                // sets txVfo_/rxVfo_ — so testing them after the call sees
                // "B was already engaged" and skips the park (live-found:
                // split on the Omni never parked B). The Orion answers by
                // poll, later, and never hit this.
                const char prevTx = txVfo_, prevRx = rxVfo_;
                radio_->setVfoAssignment(m, s, t);
                // One-click split setup (no separate split button): the moment a
                // click puts VFO B on TX or RX, park B above the dial — 5 kHz
                // in voice, 1 kHz in CW. The radio's own menu copies the mode
                // to the sub, so only the dial needs setting.
                const bool bEngaged = (t == 'B' && prevTx != 'B')
                                   || (m == 'B' && prevRx != 'B');
                txVfo_ = t;
                rxVfo_ = m;
                if (bEngaged && !vfoLockB_) {       // locked B: engage without the park
                    const bool cw = rigMode_ == Mode::CWU || rigMode_ == Mode::CWL;
                    const uint64_t b = centerHz_ + (cw ? 1000 : 5000);
                    radio_->setFrequencyHz(Rx::Sub, b);
                    vfoBHz_ = b;
                    freqDispB_->setFrequency(b);
                    sinceVfoBEdit_.restart();
                }
                applyVfoColors();
                pushVfoB();
                statusBar()->showMessage(
                    QString("VFO routing: RX %1  SUB %2  TX %3%4")
                        .arg(m).arg(s).arg(t)
                        .arg(m != t ? "  (SPLIT)" : ""));
            });
    connect(routing_, &RoutingPanel::antennaRoutingEdited, this,
            [this](char a1, char a2, char rxa) {
                radio_->setAntennaRouting(a1, a2, rxa);
                statusBar()->showMessage(QString("antenna routing: ANT1=%1 ANT2=%2 RX=%3")
                                             .arg(a1).arg(a2).arg(rxa));
            });
    // Dial transfers carry MODE with the frequency (PowerSDR semantics: the
    // VFO is freq+mode). Mode commands trail the freq by 120+ ms — the Orion
    // drops commands that arrive while it's busy with a mode switch.
    connect(routing_, &RoutingPanel::copyABRequested, this, [this] {
        if (vfoLockB_) { statusBar()->showMessage("A>B blocked: VFO B is LOCKED"); return; }
        radio_->setFrequencyHz(Rx::Sub, centerHz_);
        vfoBHz_ = centerHz_;
        pushVfoB();
        freqDispB_->setFrequency(centerHz_);
        sinceVfoBEdit_.restart();
        // Sub mode: handled by the radio itself (menu set to copy the mode;
        // *RSM is dead on v3 firmware anyway).
        statusBar()->showMessage(QString("A>B: VFO B -> %1 MHz")
                                     .arg(centerHz_ / 1e6, 0, 'f', 6));
    });
    connect(routing_, &RoutingPanel::copyBARequested, this, [this] {
        if (vfoLockA_) { statusBar()->showMessage("B>A blocked: VFO A is LOCKED"); return; }
        tuneAbsolute(vfoBHz_);
        QTimer::singleShot(120, this, [this, m = subMode_] {
            applyMode(m);
            panel_->showMode(m);
        });
        statusBar()->showMessage(QString("B>A: VFO A -> %1 MHz")
                                     .arg(vfoBHz_ / 1e6, 0, 'f', 6));
    });
    connect(routing_, &RoutingPanel::swapABRequested, this, [this] {
        if (vfoLockA_ || vfoLockB_) {
            statusBar()->showMessage(QString("A<>B blocked: VFO %1 is LOCKED")
                                         .arg(vfoLockA_ ? 'A' : 'B'));
            return;
        }
        const uint64_t a = centerHz_, b = vfoBHz_;
        const Mode ma = rigMode_, mb = subMode_;
        radio_->setFrequencyHz(Rx::Sub, a);
        vfoBHz_ = a;
        pushVfoB();
        freqDispB_->setFrequency(a);
        sinceVfoBEdit_.restart();
        tuneAbsolute(b);
        if (mb != ma) {                              // bring B's mode to the main RX
            QTimer::singleShot(120, this, [this, mb] {
                applyMode(mb);
                panel_->showMode(mb);
            });
        }
        statusBar()->showMessage(QString("A<>B: %1 <-> %2 MHz")
                                     .arg(b / 1e6, 0, 'f', 6).arg(a / 1e6, 0, 'f', 6));
    });
    connect(radio_, &RadioController::vfoAssignmentReported, this,
            [this](char m, char s, char t) {
                routing_->showVfoAssignment(m, s, t);
                txVfo_ = t;
                rxVfo_ = m;
                applyVfoColors();
                pushVfoB();
            });
    connect(radio_, &RadioController::antennaRoutingReported, this,
            [this](char a1, char a2, char rxa) { routing_->showAntennaRouting(a1, a2, rxa); });
    // Panel layout's Tune split: moves TX between A and B and NOTHING else —
    // no B park, no frequency, never keys (the operator picks his spot by
    // tuning B himself; the routing grid's TX B click still parks B as
    // always). Classic never builds it.
    if (layout_->isPanel()) {
        auto* ts = new QPushButton("Tune split");
        ts->setCheckable(true);
        ts->setFocusPolicy(Qt::NoFocus);
        ts->setToolTip("Move the transmitter to VFO B (split) or back to A.\n"
                       "Only TX moves: no frequency is set and nothing keys.");
        ts->setStyleSheet(
            "QPushButton { background: " CLR_FIELD "; color: " CLR_TEXT "; border: 1px solid " CLR_LINE ";"
            " border-radius: 3px; font-size: 11px; padding: 4px 10px; }"
            "QPushButton:hover { border-color: " CLR_HOVER "; }"
            "QPushButton:checked { background: #4a3a1a; color: #ffd27a;"
            " border-color: #7a6230; font-weight: bold; }");
        connect(ts, &QPushButton::clicked, this, [this, ts](bool on) {
            const char t = on ? 'B' : 'A';
            const char m = routing_->mainRxVfo() == 'N' ? rxVfo_ : routing_->mainRxVfo();
            const char s = routing_->subRxVfo();
            radio_->setVfoAssignment(m, s, t);
            routing_->showVfoAssignment(m, s, t);
            txVfo_ = t;
            rxVfo_ = m;
            ts->setText(on ? "TX back to A" : "Tune split");
            applyVfoColors();
            pushVfoB();
            statusBar()->showMessage(on ? "Split: TX on VFO B (frequency untouched)"
                                        : "TX back on VFO A");
        });
        connect(radio_, &RadioController::vfoAssignmentReported, ts, [ts](char, char, char t) {
            const QSignalBlocker b(ts);
            ts->setChecked(t == 'B');
            ts->setText(t == 'B' ? "TX back to A" : "Tune split");
        });
        layout_->placeTransmit(ts);
    }
    if (std::getenv("TTC_TEST_XFER"))               // headless transfer exercise
        QTimer::singleShot(3000, routing_, &RoutingPanel::swapABRequested);
}

void MainWindow::setupReceiveControls() {
    connect(panel_, &ControlPanel::rxTargetChanged, this, [this](bool sub) {
        rxTarget_ = sub ? Rx::Sub : Rx::Main;
        showRxControls(rxTarget_);                   // cached values now,
        queryRxControls(rxTarget_);                  // the radio's within ~1 s
        statusBar()->showMessage(sub ? "Receive controls -> SUB (VFO B)"
                                     : "Receive controls -> MAIN (VFO A)");
    });
    connect(panel_, &ControlPanel::agcSelected, this,
            [this](char a) { radio_->setAgc(rxTarget_, a);
                             rxCtl_[rxTarget_ == Rx::Main ? 0 : 1].agc = a; });
    connect(panel_, &ControlPanel::agcThresholdChanged, this, [this](int uv) {
        const Rx rx = rxTarget_;
        radio_->setAgcThreshold(rx, uv);
        statusBar()->showMessage(QString("%1 AGC threshold -> %2 µV")
                                     .arg(rx == Rx::Main ? "MAIN" : "SUB").arg(uv));
        // Read back shortly: the radio quantizes, show its real value.
        QTimer::singleShot(300, this, [this, rx] { radio_->queryAgcThreshold(rx); });
    });
    connect(radio_, &RadioController::agcThresholdReported, this,
            [this](Rx rx, double uv) {
                rxCtl_[rx == Rx::Main ? 0 : 1].thr = uv;
                if (rx == rxTarget_) panel_->showAgcThreshold(uv);
            });
    connect(panel_, &ControlPanel::agcHangChanged, this, [this](int tenths) {
        const Rx rx = rxTarget_;
        radio_->setAgcHang(rx, tenths / 10.0);
        statusBar()->showMessage(tenths == 0
                                     ? QString("%1 AGC hang -> off")
                                           .arg(rx == Rx::Main ? "MAIN" : "SUB")
                                     : QString("%1 AGC hang -> %2 s")
                                           .arg(rx == Rx::Main ? "MAIN" : "SUB")
                                           .arg(tenths / 10.0, 0, 'f', 1));
        QTimer::singleShot(300, this, [this, rx] { radio_->queryAgcHang(rx); });
    });
    connect(radio_, &RadioController::agcHangReported, this,
            [this](Rx rx, double sec) {
                rxCtl_[rx == Rx::Main ? 0 : 1].hang = sec;
                if (rx == rxTarget_) panel_->showAgcHang(sec);
            });
    connect(panel_, &ControlPanel::agcDecayChanged, this, [this](int rate) {
        const Rx rx = rxTarget_;
        radio_->setAgcDecay(rx, rate);
        statusBar()->showMessage(QString("%1 AGC decay -> %2")
                                     .arg(rx == Rx::Main ? "MAIN" : "SUB").arg(rate));
        QTimer::singleShot(300, this, [this, rx] { radio_->queryAgcDecay(rx); });
    });
    connect(radio_, &RadioController::agcDecayReported, this,
            [this](Rx rx, int rate) {
                rxCtl_[rx == Rx::Main ? 0 : 1].decay = rate;
                if (rx == rxTarget_) panel_->showAgcDecay(rate);
            });
    connect(panel_, &ControlPanel::attenSelected, this,
            [this](int s) { radio_->setAttenuator(rxTarget_, s); });
    connect(panel_, &ControlPanel::preampToggled, this,
            [this](bool on) { radio_->setPreamp(rxTarget_, on); });
    connect(panel_, &ControlPanel::rfGainChanged, this,
            [this](int g) { radio_->setRfGain(rxTarget_, g); });
    connect(panel_, &ControlPanel::nrChanged, this,
            [this](int v) { radio_->setNoiseReduction(rxTarget_, v); });
    connect(panel_, &ControlPanel::nbChanged, this,
            [this](int v) { radio_->setNoiseBlanker(rxTarget_, v); });
    connect(panel_, &ControlPanel::autoNotchChanged, this,
            [this](int v) { radio_->setAutoNotch(rxTarget_, v); });
    connect(radio_, &RadioController::bandwidthReported, this, [this](Rx rx, int bw) {
        if (rx == Rx::Sub) {
            if (sinceSubFilterEdit_.isValid()
                && sinceSubFilterEdit_.elapsed() < 2000) return;  // mid/just-dragged
            if (bw != subBwHz_) { subBwHz_ = bw; pushVfoB(); }
            return;
        }
        rigctld_.cacheBandwidth(bw);
        if (bw != rigBwHz_) { rigBwHz_ = bw; refreshPassbandOverlay(); bandStamp_->start(); }
    });
    connect(radio_, &RadioController::pbtReported, this, [this](Rx rx, int pbt) {
        if (rx == Rx::Sub) {
            if (sinceSubFilterEdit_.isValid()
                && sinceSubFilterEdit_.elapsed() < 2000) return;  // mid/just-dragged
            if (pbt != subPbtHz_) { subPbtHz_ = pbt; pushVfoB(); }
            return;
        }
        panel_->showPbt(pbt);
        if (pbt != rigPbtHz_) { rigPbtHz_ = pbt; refreshPassbandOverlay(); bandStamp_->start(); }
    });
}

void MainWindow::setupPanDrags() {
    // Slide VFO B on the panadapter (grab its tint/line, or Shift+click to
    // drop it on a station) — the pileup "get my TX dead on the spot" moves.
    // Drags stream *BF coalesced to ~25 writes/sec like the filter drags.
    bfTx_ = new QTimer(this);
    bfTx_->setInterval(40);
    connect(bfTx_, &QTimer::timeout, this, [this] {
        if (!bfDirty_) { bfTx_->stop(); return; }
        bfDirty_ = false;
        radio_->setFrequencyHz(Rx::Sub, pendBHz_);
    });
    connect(pan_, &PanadapterWidget::vfoBDragged, this, [this](int off) {
        const uint64_t hz =
            static_cast<uint64_t>(static_cast<qint64>(centerHz_) + off);
        vfoBHz_ = hz;
        freqDispB_->setFrequency(hz);
        sinceVfoBEdit_.restart();
        pendBHz_ = hz;
        bfDirty_ = true;
        if (!bfTx_->isActive()) bfTx_->start();
        statusBar()->showMessage(QString("VFO B -> %1 MHz%2")
                                     .arg(hz / 1e6, 0, 'f', 6)
                                     .arg(txVfo_ == 'B' ? "  (TX)" : ""));
    });
    // Drag the A dial line: stream full retunes (radio + SDR + view recenter),
    // coalesced a bit slower than B since each one moves the whole display.
    afTx_ = new QTimer(this);
    afTx_->setInterval(60);
    connect(afTx_, &QTimer::timeout, this, [this] {
        if (!afDirty_) { afTx_->stop(); return; }
        afDirty_ = false;
        tuneAbsolute(pendAHz_);
    });
    connect(pan_, &PanadapterWidget::vfoADragged, this, [this](uint64_t hz) {
        pendAHz_ = hz;
        afDirty_ = true;
        if (!afTx_->isActive()) afTx_->start();
        statusBar()->showMessage(QString("VFO A -> %1 MHz").arg(hz / 1e6, 0, 'f', 6));
    });
    // B filter edge drags -> sub RX filter (*RSF/*RSP), decomposed with the
    // same exact edgesFromRig inverse as A (the sub runs the main's mode).
    // Only useful when the Orion's sub-filter tracking of the main is off —
    // with sync on, the radio re-slaves the sub and the drag won't stick.
    sfTx_ = new QTimer(this);
    sfTx_->setInterval(40);
    connect(sfTx_, &QTimer::timeout, this, [this] {
        if (!subFilterDirty_) { sfTx_->stop(); return; }
        subFilterDirty_ = false;
        radio_->setBandwidthHz(Rx::Sub, pendSubBw_);
        radio_->setPbtHz(Rx::Sub, pendSubPbt_);
        subBwHz_  = pendSubBw_;                     // optimistic; poll confirms
        subPbtHz_ = pendSubPbt_;
    });
    connect(pan_, &PanadapterWidget::vfoBEditBegan, this, [this](int lo, int hi) {
        anchorSubLoHz_ = lo;   anchorSubHiHz_ = hi;
        anchorSubBwHz_ = subBwHz_;  anchorSubPbtHz_ = subPbtHz_;
    });
    connect(pan_, &PanadapterWidget::vfoBPassbandChanged, this, [this](int lo, int hi) {
        int dWidth = (hi - lo) - (anchorSubHiHz_ - anchorSubLoHz_);
        if (rigMode_ == Mode::AM) dWidth /= 2;      // drawn = 2x indicated in AM
        int dPbt;
        switch (rigMode_) {
            case Mode::USB: dPbt = lo - anchorSubLoHz_;  break;
            case Mode::LSB: dPbt = anchorSubHiHz_ - hi;  break;
            default:
                dPbt = pbtRfSign(rigMode_)
                       * (((hi + lo) - (anchorSubHiHz_ + anchorSubLoHz_)) / 2);
                break;
        }
        pendSubBw_  = std::clamp(anchorSubBwHz_ + dWidth, 100, bwMaxFor(rigMode_));
        pendSubPbt_ = std::clamp(anchorSubPbtHz_ + dPbt, -8000, 8000);
        subFilterDirty_ = true;
        sinceSubFilterEdit_.restart();
        if (!sfTx_->isActive()) sfTx_->start();
        statusBar()->showMessage(QString("B filter -> bw %1 Hz  pbt %2 Hz")
                                     .arg(pendSubBw_).arg(pendSubPbt_));
    });
    connect(pan_, &PanadapterWidget::vfoBTuneRequested, this, [this](int off) {
        if (vfoLockB_) { statusBar()->showMessage("VFO B is LOCKED"); return; }
        if (!bViewBtn_->isChecked()) bViewBtn_->setChecked(true);  // deliberate B use
        const uint64_t hz =
            static_cast<uint64_t>(static_cast<qint64>(centerHz_) + off);
        radio_->setFrequencyHz(Rx::Sub, hz);
        vfoBHz_ = hz;
        freqDispB_->setFrequency(hz);
        sinceVfoBEdit_.restart();
        pushVfoB();
        statusBar()->showMessage(QString("VFO B -> %1 MHz%2")
                                     .arg(hz / 1e6, 0, 'f', 6)
                                     .arg(txVfo_ == 'B' ? "  (TX)" : ""));
    });
}

void MainWindow::setupFilterBox() {
    // PBT back to the detent: sidebar button or double-click a passband edge.
    // Bandwidth and dial untouched — the filter just slides back to center.
    const auto zeroPbt = [this] {
        filterTx_->stop();                          // drop any stale pending PBT
        filterDirty_ = false;
        radio_->setPbtHz(Rx::Main, 0);
        rigPbtHz_ = 0;
        panel_->showPbt(0);
        sinceFilterEdit_.invalidate();              // explicit action: refresh now
        refreshPassbandOverlay();
        statusBar()->showMessage("PBT -> 0");
    };
    connect(panel_, &ControlPanel::pbtZeroRequested, this, zeroPbt);
    connect(filterBox_, &FilterBox::pbtZeroRequested, this, zeroPbt);
    connect(filterBox_, &FilterBox::widthRequested, this, [this](int bw) {
        radio_->setBandwidthHz(rxTarget_, bw);
        if (rxTarget_ == Rx::Sub) {
            subBwHz_ = bw;                          // optimistic; poll confirms
            sinceSubFilterEdit_.restart();
            pushVfoB();
        } else {
            rigBwHz_ = bw;
            rigctld_.cacheBandwidth(bw);
            sinceFilterEdit_.invalidate();          // a drag's hold-off must not
            refreshPassbandOverlay();               // swallow this repaint
            if (bandStamp_) bandStamp_->start();
        }
        statusBar()->showMessage(QString("filter -> %1 Hz").arg(bw), 3000);
    });
    // The box mirrors the radio at 2 Hz; the modes that save and restore the
    // width on exit (RTTY, FreeDV, SAM) own it while they are on.
    auto* filterTick = new QTimer(this);
    filterTick->setInterval(500);
    connect(filterTick, &QTimer::timeout, this, [this] {
        const bool sub = rxTarget_ == Rx::Sub;
        filterBox_->setLocked(rttyMode_ || fdvMode_ || samActive_,
                              rttyMode_ ? "RTTY" : fdvMode_ ? "FreeDV" : "SAM");
        filterBox_->showState(rigMode_, sub ? subBwHz_ : rigBwHz_, sub);
    });
    filterTick->start();
    connect(pan_, &PanadapterWidget::pbtZeroRequested, this, zeroPbt);
    // Same detent snap for VFO B (double-click a B filter edge): the sub
    // PBT drifts just like the main's when working its filter edges.
    connect(pan_, &PanadapterWidget::vfoBPbtZeroRequested, this, [this] {
        sfTx_->stop();                              // drop any stale pending PBT
        subFilterDirty_ = false;
        radio_->setPbtHz(Rx::Sub, 0);
        subPbtHz_ = 0;
        sinceSubFilterEdit_.invalidate();           // explicit action: redraw now
        pushVfoB();
        statusBar()->showMessage("VFO B PBT -> 0");
    });
    // Sidebar PBT slider: deliberate shifts (already coalesced in the panel).
    connect(panel_, &ControlPanel::pbtChanged, this, [this](int hz) {
        radio_->setPbtHz(Rx::Main, hz);
        rigPbtHz_ = hz;
        sinceFilterEdit_.invalidate();              // explicit action: redraw now
        refreshPassbandOverlay();
        sinceFilterEdit_.restart();                 // ...then guard the poll echo
        statusBar()->showMessage(QString("PBT -> %1%2 Hz")
                                     .arg(hz > 0 ? "+" : "").arg(hz));
    });
}

void MainWindow::setupDialFollow() {
    // The radio reported its frequency (startup sync or dial-follow poll): keep the
    // rigctld cache and the panadapter center locked to the physical VFO.
    connect(radio_, &RadioController::frequencyReported, this,
            [this](Rx rx, uint64_t hz) {
                if (rx == Rx::Sub) {                 // VFO B: display-follow only
                    if (!sinceVfoBEdit_.isValid() || sinceVfoBEdit_.elapsed() > 1500) {
                        vfoBHz_ = hz;
                        freqDispB_->setFrequency(hz);
                        pushVfoB();
                    }
                    return;
                }
                awaitingFreq_ = false;               // poll answered; next one may go
                if (std::getenv("TTC_SELFTEST"))
                    std::fprintf(stderr, "[radio] VFO-A reports %.4f MHz\n", hz / 1e6);
                // Band change: the Omni recalls its per-band antenna on its
                // own (6 m -> ANT2 etc.) — re-ask *C1V so the routing matrix
                // follows the relay instead of showing the old band's port.
                if (const int b = bandIndexOf(hz); b != antBand_) {
                    antBand_ = b;
                    if (radioDevUsed_.startsWith("udp:")) radio_->queryAntenna();
                }
                if (hz != centerHz_) {
                    // Right after a click-to-tune the radio takes a few hundred ms to
                    // settle; stale reads must not "confirm" the old frequency and
                    // yank the tune back. Ignore dial-follow during that window.
                    if (sinceTune_.isValid() && sinceTune_.elapsed() < 1500) return;
                    // A smooth knob spin moves only tens of kHz between polls, so
                    // follow those single reads live — freezing until two reads
                    // agree is what made the pan lag behind the dial. A stray
                    // mangled frame within this window is harmless (it self-
                    // corrects on the next poll). Only a big jump (band change, or
                    // a garbled frame that still parsed as a plausible frequency)
                    // waits for two consecutive identical reads before we yank the
                    // dial there.
                    constexpr uint64_t kFollowJumpHz = 100000;   // 100 kHz
                    const uint64_t delta =
                        hz > centerHz_ ? hz - centerHz_ : centerHz_ - hz;
                    if (delta > kFollowJumpHz && hz != pendingHz_) {
                        pendingHz_ = hz;
                        return;
                    }
                    pendingHz_ = hz;
                    sinceDialMove_.restart();            // burst the ?AF poll (B)
                    const uint64_t prevDial = centerHz_;
                    centerHz_ = hz;
                    rigctld_.cacheFrequency(hz);     // cache only debounce-confirmed values
                    freqDisp_->setFrequency(hz);
                    pan_->setCenterHz(hz);           // keep grid labels on the dial
                    syncBandRegister();              // mirror the move into the stack
                    retuneSdrFor(hz, prevDial);      // CTUN-aware LO policy
                    statusBar()->showMessage(
                        QString("radio %1 MHz  |  panadapter following").arg(hz / 1e6, 0, 'f', 4));
                }
            });
}

void MainWindow::setupShortcuts() {
    // CW keys — Z: 0-beat the strongest signal in the passband; X: CW⇄CWR
    // flip (same note pitch both ways = exactly zero-beat, works by ear).
    // Guarded so typing a Z or X into the CALL/GRID fields never fires them.
    const auto keyGuard = [](auto fn) {
        return [fn] {
            if (qobject_cast<QLineEdit*>(QApplication::focusWidget())) return;
            fn();
        };
    };
    connect(new QShortcut(QKeySequence(Qt::Key_Z), this), &QShortcut::activated,
            this, keyGuard([this] { zeroBeat(); }));
    connect(new QShortcut(QKeySequence(Qt::Key_X), this), &QShortcut::activated,
            this, keyGuard([this] { flipCwSideband(); }));
    // Space = MOX on / MOX off (operator's ask), exactly a click on MOX —
    // same failsafe, same TUNE interlock. It transmits, so it is fenced off
    // from typing: a focused text box (CALL, GRID, the contest deck's call
    // field, which uses Space itself, any spin box or log editor) takes the
    // key first, and the guard below re-checks; holding the bar down does
    // not chatter the rig (no auto-repeat).
    {
        auto* space = new QShortcut(QKeySequence(Qt::Key_Space), this);
        space->setAutoRepeat(false);
        connect(space, &QShortcut::activated, this, [this] {
            QWidget* f = QApplication::focusWidget();
            if (qobject_cast<QLineEdit*>(f) || qobject_cast<QAbstractSpinBox*>(f)
                || qobject_cast<QTextEdit*>(f) || qobject_cast<QPlainTextEdit*>(f))
                return;
            if (auto* cb = qobject_cast<QComboBox*>(f); cb && cb->isEditable())
                return;
            txBar_->toggleMox();
        });
    }
}

} // namespace ttc
