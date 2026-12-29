// SPDX-License-Identifier: GPL-2.0-or-later
// Transmit: the TX bar, DVR and voice keyer, metering, and the reports that
// keep the TX controls in step with the radio.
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

void MainWindow::setupMeters() {
    // Radio state -> control surface (front-panel changes reflect on screen).
    connect(radio_, &RadioController::sMeterReported, this, [this](int mainRaw, int) {
        if (std::getenv("TTC_SELFTEST")) {
            static int n = 0;
            if (++n % 4 == 1) std::fprintf(stderr, "[radio] S-meter main raw %d\n", mainRaw);
        }
        smeter_->setRawLevel(mainRaw);
        lastRadioDbS9_ = SMeterWidget::rawToDbS9(mainRaw);   // for SDR-meter cal
        rigctld_.cachePtt(false);                   // radio answered in receive
    });
    // SDR-source S-meter calibration: pin the SDR's passband-power reading to
    // the radio's meter at a moment the radio is honest (RF gain full up).
    // One offset, stored; the gRdB/LNA compensation keeps it valid across
    // every gain-slider move afterward.
    sdrCalDb_ = QSettings().value(key::sdrSmeterCalDb, 0.0).toDouble();
    connect(smeter_, &SMeterWidget::calibrateRequested, this, [this] {
        if (std::isnan(lastRadioDbS9_) || std::isnan(lastSdrMeasDb_)) {
            statusBar()->showMessage(
                "S-meter cal needs a radio reading and a running SDR — "
                "connect both, then try again", 6000);
            return;
        }
        sdrCalDb_ = lastRadioDbS9_ - lastSdrMeasDb_;
        QSettings().setValue(key::sdrSmeterCalDb, sdrCalDb_);
        smeter_->useSdrSource();          // calibrating implies wanting it
        statusBar()->showMessage(
            QString("S-meter calibrated and switched to SDR source "
                    "(offset %1 dB) — RF gain can go back down")
                .arg(sdrCalDb_, 0, 'f', 1), 8000);
    });
    // TX monitor state: the radio answers the meter poll in TX format
    // only while keyed — the cleanest transmit indicator we have.
    connect(radio_, &RadioController::txMeterReported, this,
            [this](double, double, double) { radioTx_ = true; });
    connect(radio_, &RadioController::sMeterReported, this,
            [this](int, int) { radioTx_ = false; });
    connect(radio_, &RadioController::txMeterReported, this,
            [this](double fwd, double ref, double swr) {
                smeter_->setTxLevel(fwd, ref, swr);
                rigctld_.cachePtt(true);            // radio is provably keyed
                // Amp protection, fast path: actual forward power well above
                // the drive limit while keyed -> command the power back down.
                if (txBar_->ampMode() && fwd > txBar_->ampLimit() * 1.15
                    && (!sinceEnforce_.isValid() || sinceEnforce_.elapsed() > 1000)) {
                    sinceEnforce_.restart();
                    radio_->setTxPower(txBar_->ampLimit());
                    txBar_->showTxPower(txBar_->ampLimit());
                    statusBar()->showMessage(
                        QString("AMP LIMIT: %1 W measured, drive forced to %2")
                            .arg(fwd, 0, 'f', 0).arg(txBar_->ampLimit()));
                }
            });

    // SWR sweep taps the same TX metering: keep the newest reading + time.
    connect(radio_, &RadioController::txMeterReported, this,
            [this](double, double, double swr) {
                lastSwr_ = swr;
                lastSwrMs_ = QDateTime::currentMSecsSinceEpoch();
                // Tuner form's live SWR, when no wattmeter is answering.
                if (tuneEntryDlg_ && radioTx_ && !meterSwrReady())
                    tuneEntryDlg_->setLiveSwr(swr);
            });
    curAntenna_ = QSettings().value(key::swrCurrentAntenna).toString();
    loadTuneTable();                               // tuner/amp settings box
    connect(tuneCard_, &TuneBoxWidget::clicked, this,
            &MainWindow::openTuneEntryHere);
    connect(tuneCard_, &TuneBoxWidget::menuRequested, this,
            &MainWindow::showTuneBoxMenu);
    connect(tuneCard_, &TuneBoxWidget::antennaChosen, this,
            &MainWindow::setAntenna);
    loadSwrRuns();                                 // antenna+band curves from disk
    pan_->setShowSwr(QSettings().value(key::swrShow, true).toBool());
    refreshSwrOverlay();
    // Panic key: ESC drops a running SWR sweep (carrier off, all restored).
    auto* swrEsc = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(swrEsc, &QShortcut::activated, this, [this] {
        if (swrSweeping_) stopSwrSweep(false);
    });
}

void MainWindow::setupTxBar() {
    // TX bar <-> radio.
    connect(txBar_, &TxBar::txPowerChanged, this,
            [this](int p) { radio_->setTxPower(p); });
    connect(txBar_, &TxBar::micGainChanged, this,
            [this](int p) {
                if (!liveNet_) { radio_->setMicGain(p); return; }
                QSettings().setValue(key::radioLiveNetLevel, p);
                radio_->setAuxInputGain(p);        // the stream's level
            });
    connect(audioPanel_, &AudioPanel::monitorChanged, this,
            [this](int p) { radio_->setMonitor(p); });
    connect(txBar_, &TxBar::txFilterChanged, this, [this](int hz) {
        txBwHz_ = hz;
        radio_->setTxFilter(hz);
    });
    connect(txBar_, &TxBar::speechProcChanged, this, [this](int l) {
        if (!digital_) lastSpeechProc_ = l;
        radio_->setSpeechProc(l);
    });
    connect(txBar_, &TxBar::profileRecalled, this, &MainWindow::applyTxProfile);
    connect(txBar_, &TxBar::profileSaveRequested, this, &MainWindow::saveTxProfile);
    connect(txBar_, &TxBar::tunerEnableToggled, this, [this](bool on) {
        tunerOn_ = on;
        radio_->setTunerEnabled(on);
    });
    tuneTimeout_ = new QTimer(this);
    tuneTimeout_->setSingleShot(true);
    tuneTimeout_->setInterval(15000);              // carrier never outlives 15 s
    connect(tuneTimeout_, &QTimer::timeout, this, &MainWindow::stopManualTune);
    connect(txBar_, &TxBar::tuneToggled, this, [this](bool on) {
        if (!on) { stopManualTune(); return; }
        if (tunerOn_) {
            // Internal tuner enabled: the radio runs its own cycle (*TTT
            // generates its own carrier and drops it when matched).
            radio_->startTune();
            statusBar()->showMessage("internal tuner: tune cycle started");
            txBar_->showTuneActive(false);         // momentary in this mode
            return;
        }
        startManualTune();
    });
    connect(txBar_, &TxBar::tuneContextRequested, this,
            &MainWindow::showSwrMenu);
    // MOX = manual voice transmit: key the rig in its current (SSB) mode so
    // the mic / TRIP stream goes out — no carrier, no mode change. A failsafe
    // timer drops the key if it's left on, so a forgotten MOX can't hold the
    // transmitter up. Mutually exclusive with TUNE.
    moxFailsafe_ = new QTimer(this);
    moxFailsafe_->setSingleShot(true);
    moxFailsafe_->setInterval(180000);            // 3 min runaway guard
    connect(moxFailsafe_, &QTimer::timeout, this, [this] {
        txBar_->showMoxActive(false);
        radio_->setPtt(false);
        statusBar()->showMessage("MOX failsafe: un-keyed after 3 min", 6000);
    });
    connect(txBar_, &TxBar::moxToggled, this, [this](bool on) {
        if (on && winlinkActive_) {                // Pat owns the transmitter now
            txBar_->showMoxActive(false);
            statusBar()->showMessage("MOX refused: a Winlink session is on the air", 6000);
            return;
        }
        if (on && wsjtxTransmitting()) {
            txBar_->showMoxActive(false);
            statusBar()->showMessage("MOX refused: WSJT-X is transmitting", 6000);
            return;
        }
        if (on && tuneTimeout_->isActive()) {      // never both keyed at once
            txBar_->showTuneActive(false);
            stopManualTune();
        }
        // RTTY: MOX on = key up with the modem diddling (held); MOX off =
        // let what is queued play out, then PTT drops on txDrained.
        if (rttyMode_) {
            if (on) rttySend(QString(), /*hold*/ true);
            else rttyEndOver();
            return;
        }
        // RADE: the end of over (callsign) must be on the air before PTT
        // drops — hold the key until LiveVoice says it has played out
        // (~0.5-0.9 s), with a 2 s backstop.
        if (!on && radeTxOn_ && live_ && live_->rade()) {
            radeUnkeyPending_ = true;
            moxFailsafe_->stop();
            live_->endOverRade();
            statusBar()->showMessage("RADE: sending the end of over with your call…");
            QTimer::singleShot(2000, this, [this] {
                if (!radeUnkeyPending_) return;
                radeUnkeyPending_ = false;
                radio_->setPtt(false);
                statusBar()->showMessage("RADE: un-keyed (end-of-over backstop)", 4000);
            });
            return;
        }
        radeUnkeyPending_ = false;
        radio_->setPtt(on);
        if (on) {
            moxFailsafe_->start();
            statusBar()->showMessage(radeTxOn_
                ? QStringLiteral("MOX: transmitting RADE — talk; MOX / space again to end the over")
                : QStringLiteral("MOX: transmitting — click MOX to un-key"));
        } else {
            moxFailsafe_->stop();
            statusBar()->showMessage("MOX: un-keyed", 3000);
        }
    });
    connect(txBar_, &TxBar::tuneLevelChanged, this, [](int w) {
        QSettings().setValue(key::tunePower, w);
    });
    txBar_->setTuneLevel(QSettings().value(key::tunePower, 20).toInt());
}

void MainWindow::setupDvr() {
    // DVR + voice keyer. Audio rides the same SignaLink (USB codec) path
    // fldigi uses: off-air takes are captured from its input (the radio's
    // line out), VK/retransmit playback goes out its output into the radio
    // with CAT PTT held — the SignaLink's own VOX keys as backup, so this
    // works on both radios even where CAT TX audio config doesn't.
    dvr_ = new ClipDeck(this);
    {
        const QString radioMatch = ClipDeck::radioAudioMatch();
        radioSink_   = ClipDeck::findSink(radioMatch);
        radioSource_ = ClipDeck::findSource(radioMatch);
        radioAudioMatch_ = radioMatch;             // VK mic: resolved per take
    }
    QDir().mkpath(dvrDir());
    refreshVkLoaded();
    // Any DVR click while the deck runs means "stop that" — the finished()
    // handler clears the lights and drops PTT, so just stop and swallow. A
    // keyed-but-not-yet-playing state is the arming window (line-in switch
    // settling): unwind it directly, the deck has nothing to stop yet.
    const auto dvrBusy = [this] { return stopVoicePlayback(); };
    connect(txBar_, &TxBar::dvrRecordClicked, this, [this, dvrBusy] {
        if (dvrBusy()) return;
        if (radioSource_.isEmpty()) {
            statusBar()->showMessage("DVR: radio sound device (SignaLink) not found");
            return;
        }
        dvrLastRx_ = dvrDir() + QString("/rx-%1.wav").arg(
            QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
        if (dvr_->record(dvrLastRx_, radioSource_)) {
            dvrJustRecorded_ = dvrLastRx_;
            txBar_->showDvrRecording(-1);
            statusBar()->showMessage("DVR: recording off air -> "
                + QFileInfo(dvrLastRx_).fileName() + "   (REC again to stop)");
        }
    });
    connect(txBar_, &TxBar::dvrPlayClicked, this, [this, dvrBusy](bool overAir) {
        if (dvrBusy()) return;
        if (overAir && wsjtxTransmitting()) {
            statusBar()->showMessage("Replay refused: WSJT-X is transmitting", 6000);
            return;
        }
        if (overAir && (winlinkActive_ || fdvMode_ || rttyMode_)) {
            statusBar()->showMessage("Replay refused: Winlink / FreeDV / RTTY owns the transmitter", 6000);
            return;
        }
        QString f = dvrLastRx_;
        if (f.isEmpty()) {                         // newest take from an earlier run
            const QFileInfoList takes = QDir(dvrDir()).entryInfoList(
                {"rx-*.wav"}, QDir::Files, QDir::Name);
            if (!takes.isEmpty()) f = takes.last().filePath();
        }
        if (f.isEmpty() || !QFileInfo::exists(f)) {
            statusBar()->showMessage("DVR: nothing recorded yet");
            return;
        }
        // Over-air: remote rides the Ethernet stream; serial the SignaLink.
        if (overAir && !radioDevUsed_.startsWith("udp:")
            && radioSink_.isEmpty()) {
            statusBar()->showMessage("DVR: radio sound device (SignaLink) not found");
            return;
        }
        if (overAir) {
            dvrPlayOverAir(f, -1);
        } else if (dvr_->play(f, QString())) {
            txBar_->showDvrPlaying(-1, false);
            statusBar()->showMessage(
                QString("DVR: playing %1 on the speakers  (left-click PLAY "
                        "transmits it)").arg(QFileInfo(f).fileName()));
        }
    });
    connect(txBar_, &TxBar::vkClicked, this, [this, dvrBusy](int slot) {
        if (dvrBusy()) return;
        if (winlinkActive_) {
            statusBar()->showMessage("Voice keyer refused: a Winlink session is on the air", 6000);
            return;
        }
        if (wsjtxTransmitting()) {
            statusBar()->showMessage("Voice keyer refused: WSJT-X is transmitting", 6000);
            return;
        }
        if (fdvMode_) {
            statusBar()->showMessage("Voice keyer refused: FreeDV transmits RADE (the VK is analog)", 6000);
            return;
        }
        if (rttyMode_) {
            statusBar()->showMessage("Voice keyer refused: RTTY owns the SignaLink", 6000);
            return;
        }
        playVoiceSlot(slot);
    });
    connect(txBar_, &TxBar::liveMicToggled, this, [this](bool on) {
        if (fdvMode_) {                            // FreeDV owns the LIVE path
            txBar_->showLiveMic(liveMic_);
            statusBar()->showMessage("LIVE is RADE in FreeDV mode — leave FreeDV for voice LIVE", 6000);
            return;
        }
        if (rttyMode_ && on) {
            txBar_->showLiveMic(false);
            statusBar()->showMessage("LIVE refused: RTTY owns the SignaLink — leave RTTY for voice", 6000);
            return;
        }
        userLive(on);
    });
    connect(txBar_, &TxBar::liveMicMenuRequested, this, &MainWindow::showVoiceEq);
    connect(txBar_, &TxBar::vkPreviewClicked, this, [this, dvrBusy](int slot) {
        if (dvrBusy()) return;
        previewVoiceSlot(slot);
    });
    // A take records to a side file and only replaces the slot's message
    // once dvrStopped has checked it holds real audio (live-found: two VK
    // slots sat full of silence for weeks, transmitting dead air).
    connect(txBar_, &TxBar::vkRecordClicked, this, [this, dvrBusy](int slot) {
        if (dvrBusy()) return;
        QString why;
        const QString mic = vkMicSource(&why);
        if (mic.isEmpty()) {
            statusBar()->showMessage("VK: " + why, 10000);
            return;
        }
        const QString take = vkTakePath(slot);
        QFile::remove(take);
        if (dvr_->record(take, mic)) {
            dvrJustRecorded_ = take;
            vkTakeSlot_ = slot;
            txBar_->showDvrRecording(slot);
            statusBar()->showMessage(QString(
                "VK%1: recording from %2 — click it to stop")
                .arg(slot + 1).arg(ClipDeck::sourceLabel(mic)));
        }
    });
    connect(dvr_, &ClipDeck::finished, this, &MainWindow::dvrStopped);
    // (playVoiceSlot / stopVoicePlayback are the same paths the VK
    // buttons use, split out so the contest deck's phone F-keys and Esc
    // ride them too.)
    connect(dvr_, &ClipDeck::failed, this, [this](const QString& why) {
        statusBar()->showMessage("DVR: " + why);
    });
}

void MainWindow::setupTxReports() {
    // Digital/voice audio switch: line-in for digital, mic for voice.
    {
        QSettings s;
        lastMicGain_    = s.value(key::audioVoiceMic, 51).toInt();
        lastSpeechProc_ = s.value(key::audioVoiceSpeech, 2).toInt();
    }
    connect(panel_, &ControlPanel::digitalToggled, this, [this](bool on) {
        if (fdvMode_ && !on) {                     // RADE rides the line input
            panel_->showDigital(true);
            statusBar()->showMessage("DIG stays on in FreeDV — leave FreeDV to go back to the mic", 6000);
            return;
        }
        if (rttyMode_ && !on) {                    // AFSK rides the line input
            panel_->showDigital(true);
            statusBar()->showMessage("DIG stays on in RTTY — leave RTTY to go back to the mic", 6000);
            return;
        }
        setDigitalMode(on);
    });
    connect(txBar_, &TxBar::ampModeChanged, this, [this](bool on, int limit) {
        QSettings s;
        s.setValue(key::ampEnabled, on);
        s.setValue(key::ampLimit, limit);
        if (on) radio_->queryTxPower();              // check the current drive now
        statusBar()->showMessage(on ? QString("amp mode: drive capped at %1 W").arg(limit)
                                    : "amp mode off");
    });
    connect(radio_, &RadioController::txPowerReported, this, [this](int p) {
        lastTxPwr_ = p;                             // for restore after manual tune
        if (tuning_) return;                        // don't fight the tune carrier
        // Amp protection, slow path: the periodic ?TP poll catches a front-
        // panel PWR change above the limit even when not transmitting.
        if (txBar_->ampMode() && p > txBar_->ampLimit()) {
            if (!sinceEnforce_.isValid() || sinceEnforce_.elapsed() > 1000) {
                sinceEnforce_.restart();
                radio_->setTxPower(txBar_->ampLimit());
                statusBar()->showMessage(
                    QString("AMP LIMIT: drive %1 forced back to %2 W")
                        .arg(p).arg(txBar_->ampLimit()));
            }
            txBar_->showTxPower(txBar_->ampLimit());
            return;
        }
        txBar_->showTxPower(p);
    });
    connect(radio_, &RadioController::micGainReported, this, [this](int p) {
        if (pttDigSwap_ || dvrTripSwap_) return;   // the stream's level, not his mic
        if (liveNet_) { txBar_->showMicGain(p); return; }
        txBar_->showMicGain(p);
        micNow_ = p;
        // Learn the voice mic setting — but never learn 0: mic 0 is the
        // digital line-in switch, and adopting it (e.g. console started
        // while the radio was still in a digital session) poisons the
        // restore so DIG-off "resets" to zero.
        if (!digital_ && p > 0) lastMicGain_ = p;
    });
    connect(radio_, &RadioController::speechProcReported, this, [this](int l) {
        // Proc 0 is a legitimate voice setting, so gate the learn on the
        // radio actually being in voice (mic up) — otherwise a leftover
        // digital state (mic 0 + proc 0) records proc "off" as the setup.
        if (!digital_ && micNow_ > 0) lastSpeechProc_ = l;
        txBar_->showSpeechProc(l);
    });
    connect(radio_, &RadioController::txFilterReported, this, [this](int hz) {
        txBwHz_ = hz;
        txBar_->showTxFilter(hz);
    });
    connect(radio_, &RadioController::monitorReported, this,
            [this](int p) { audioPanel_->showMonitor(p); });
    connect(radio_, &RadioController::afVolumeReported, this, [this](Rx rx, int p) {
        const int i = rx == Rx::Main ? 0 : 1;
        if (muted_[i]) return;                     // muted: 0 expected, keep slider
        vol_[i] = p;
        const QSignalBlocker b(volSl_[i]);
        volSl_[i]->setValue(p);
        volLbl_[i]->setText(QString::number(p));
    });
    connect(radio_, &RadioController::tunerReported, this, [this](bool on) {
        tunerOn_ = on;
        txBar_->showTuner(on);
    });
    connect(radio_, &RadioController::vfoLockReported, this, [this](char vfo, bool locked) {
        const int i = vfo == 'B' ? 1 : 0;
        (i == 0 ? vfoLockA_ : vfoLockB_) = locked;
        const QSignalBlocker b(lockBtn_[i]);        // reflect, don't re-send
        lockBtn_[i]->setChecked(locked);
        pan_->setVfoLocks(vfoLockA_, vfoLockB_);
    });

    // rigctld PTT (WSJT-X / fldigi keying through :4532). The 't' reply
    // tracks the radio's true T/R state via the metering replies.
    // Over Ethernet with TX audio on, CAT keying streams the Digital device
    // (WSJT-X's output) rather than the mic MOX uses; the mic choice comes
    // back at un-key, the same swap the DVR makes. With the Remote FT8 menu
    // tick the stream is on for CAT keying whatever TX audio says.
    connect(&rigctld_, &RigctldServer::pttRequested, this, [this](bool on) {
        QSettings s;
        const QString dig = s.value(key::radioTripSourceDigital).toString();
        const bool trip = s.value(key::radioTripAudio, false).toBool();
        if (on && !pttDigSwap_ && onNet() && (trip || !digSink_.isEmpty())) {
            pttSrcSave_ = s.value(key::radioTripSource).toString();
            pttTripSave_ = trip;
            // LIVE is the mic for MOX: a program keying over CAT plays into
            // the SignaLink unless remote FT8 gave it a network path.
            const bool net = !dig.isEmpty() && (!digSink_.isEmpty() || !liveNet_);
            if (net) s.setValue(key::radioTripSource, dig);
            s.setValue(key::radioTripAudio, net);
            pttDigSwap_ = true;
        }
        radio_->setPtt(on);
        if (!on && pttDigSwap_) {
            s.setValue(key::radioTripSource, pttSrcSave_);
            s.setValue(key::radioTripAudio, pttTripSave_);
            pttDigSwap_ = false;
        }
    });
}

void MainWindow::setupWattmeter() {
    // External RF wattmeter. Opt-in: a station without one never opens a
    // port and the SWR sweep keeps reading the radio, so this is invisible
    // unless you have the hardware. meter/model picks the instrument:
    // "lp100a" (TelePost LP-100A, vector — sweeps get R+jX and the Smith
    // chart) or "powermaster" (Array Solutions PowerMaster, fast scalar —
    // SWR curves only). The meter/* keys default from the older lp100a/*
    // keys so existing configs keep working untouched. Device precedence
    // matches the radio's: env > setting, with no built-in default.
    {
        QSettings s;
        const bool en =
            s.value(key::meterEnabled, s.value(key::lp100aEnabled, false)).toBool();
        if (en) {
            const QString model =
                s.value(key::meterModel, "lp100a").toString();
            const char* mEnv = std::getenv("TTC_LPMETER_DEV");
            meterDevUsed_ = mEnv ? QString::fromLatin1(mEnv)
                : s.value(key::meterDevice, s.value(key::lp100aDevice)).toString();
            const QString name = model == "powermaster"
                ? QStringLiteral("PowerMaster") : QStringLiteral("LP-100A");
            meterName_ = name;
            if (model == "powermaster")
                txMeter_ = new ttc::PmMeter(this);
            else
                txMeter_ = new ttc::LpMeter(this);
            // Tuner form: SWR follows the meter only while it sees a
            // carrier (valid), so the field holds at key-up.
            connect(txMeter_, &ttc::TxMeter::reading, this,
                    [this](const ttc::TxMeter::Reading& r) {
                if (tuneEntryDlg_ && r.valid) tuneEntryDlg_->setLiveSwr(r.swr);
                // The SmartMTR face reads TX from the meter (10 Hz, |Z|/phase).
                smeter_->setExtTx(r.watts, r.swr, r.zOhm, r.phaseDeg, r.valid, r.zValid,
                                  meterName_);
            });
            if (meterHost_) meterHost_->attachTxMeter(txMeter_);
            if (meterBox_) meterBox_->attachTxMeter(txMeter_);
            connect(txMeter_, &ttc::TxMeter::aliveChanged, this,
                    [this, name](bool up) {
                statusBar()->showMessage(
                    QString("%1 wattmeter %2")
                        .arg(name, up ? "connected" : "went quiet"), 6000);
                // Connection transitions are rare and the first thing you
                // want when a headless run says the sweep read the radio.
                fprintf(stderr, "[meter] %s %s on %s\n",
                        name.toLocal8Bit().constData(),
                        up ? "connected" : "went quiet",
                        meterDevUsed_.toLocal8Bit().constData());
            });
            // Note: the console never changes either meter's mode or
            // display — operator's decision (2026-08-01), matching the
            // vendors' own practice. LpMeter::seekMode() exists, verified,
            // if that ever changes.
            if (!txMeter_->start(meterDevUsed_)) {
                txMeter_->deleteLater();
                txMeter_ = nullptr;
                meterDevUsed_.clear();
                meterName_.clear();
                statusBar()->showMessage(
                    name + ": could not open its serial port — the SWR "
                           "sweep will read the radio instead", 10000);
            } else {
                // A USB serial port OPENS whether or not the instrument is
                // powered at the far end, so start() succeeding proves
                // nothing — only a parsed frame does (live-found: the
                // FT4232H channel opened happily with the LP-100A silent,
                // and the SWR sweep drew the radio's curve while Setup
                // still said the meter was enabled). Give it a few polls,
                // then say so once. Without this a configured-but-dead
                // meter is indistinguishable from no meter at all.
                QTimer::singleShot(6000, this, [this, name] {
                    if (!txMeter_ || txMeter_->isAlive()) return;
                    statusBar()->showMessage(
                        name + " is enabled on " + meterDevUsed_
                            + " but is not answering — check that it is "
                              "powered and cabled; SWR sweeps will read the "
                              "radio instead", 15000);
                    fprintf(stderr, "[meter] %s SILENT on %s\n",
                            name.toLocal8Bit().constData(),
                            meterDevUsed_.toLocal8Bit().constData());
                });
            }
        }
    }
}

} // namespace ttc
