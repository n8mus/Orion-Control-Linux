// SPDX-License-Identifier: GPL-2.0-or-later
#include "radio/TripAudio.h"
#include "util/Keys.h"

#include <QHostAddress>
#include <QSettings>
#include <QTimer>
#include <QUdpSocket>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
constexpr int kSampleRate = 7013;
constexpr int kSamplesPerPkt = 128;
// Captured at twice the stream's rate and halved here with a steep filter:
// PipeWire's own resampler to 7013 Hz is 4 dB down at 3.0 kHz and 24 at 3.3
// (measured 2026-12-29), where the format itself reaches 3.5.
constexpr int kTaps = 255;                       // 9 ms delay
constexpr double kCutHz = 3390.0;                // -6 dB; flat to 3.25 kHz
}

namespace ttc {

TripAudio::TripAudio(QObject* parent) : QObject(parent) {
    selftest_ = qEnvironmentVariableIsSet("TTC_SELFTEST");
}

TripAudio::~TripAudio() { stop(); }

// 8 bits leave no room to waste: the stream used to be the s16's high byte
// as captured, and a computer mic at a normal Windows level peaked near
// -16 dBFS with speech at -35 -- ~39 of the 256 levels, quantization noise
// riding every word. Lowering the radio's line-in gain only made that
// quieter ("still driven hard at 27"; measured 2026-12-18). So the stream
// is brought up to the 8-bit range here (radio/tripGainDb, default +12 dB)
// and the radio's line-in gain sets the drive, as it does for digital.
QByteArray TripAudio::packetize(quint8& counter, const char* s16le, float gain) {
    QByteArray p;
    p.reserve(1 + 128);
    p.append(char(counter++));                   // wraps at 256
    const auto* s = reinterpret_cast<const uchar*>(s16le);
    for (int i = 0; i < 128; ++i) {
        const int16_t v = int16_t(s[2 * i] | (s[2 * i + 1] << 8));
        float x = float(v) / 32768.0f * gain;
        // Soft knee above 0.7 (-3 dBFS): transparent below, no hard
        // 8-bit clipping on a loud syllable.
        const float a = std::fabs(x);
        if (a > 0.7f) x = std::copysign(0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f), x);
        p.append(char(std::clamp(int(std::lround(x * 127.0f)), -127, 127)));
    }
    return p;
}

bool TripAudio::start(quint32 host, quint16 cmdPort, const QString& source) {
    if (sock_) return true;
    host_ = host;
    audioPort_ = quint16(cmdPort + 4);
    counter_ = 0;
    {
        // Voice only. Digital audio (WSJT-X / fldigi through the cable) is
        // already leveled by its program and a limiter would splatter it, and
        // LIVE's voice chain has its own make-up gain and limiter.
        QSettings st;
        const QString dig = st.value(key::radioTripSourceDigital).toString().trimmed();
        const bool digital = !dig.isEmpty() && source.trimmed() == dig;
        const bool leveled = source.trimmed() == QString(kVoiceSink) + ".monitor";
        // The chain's -1 dBFS ceiling lands on packetize()'s 0.7 knee, so
        // finished voice never goes into the soft clipper.
        gain_ = digital ? 1.0f : leveled ? 0.785f
                        : std::pow(10.0f, std::clamp(st.value("radio/tripGainDb", 12.0).toFloat(),
                                                     -20.0f, 30.0f) / 20.0f);
    }
    acc_.clear();
    half_.clear();
    pkts_ = 0;
    if (taps_.empty()) {
        taps_.resize(kTaps);
        double sum = 0;
        for (int i = 0; i < kTaps; ++i) {        // Blackman-windowed sinc
            const double t = i - (kTaps - 1) / 2.0, w = 2 * M_PI * i / (kTaps - 1);
            const double fc = kCutHz / (2.0 * kSampleRate);
            const double h = (t == 0 ? 2 * fc : std::sin(2 * M_PI * fc * t) / (M_PI * t))
                             * (0.42 - 0.5 * std::cos(w) + 0.08 * std::cos(2 * w));
            taps_[size_t(i)] = float(h);
            sum += h;
        }
        for (float& t : taps_) t = float(t / sum);
    }
    hist_.assign(kTaps - 1, 0.f);
    sock_ = new QUdpSocket(this);
    // Symmetric ports, same rule as RIP/command: bind the audio port locally.
    if (!sock_->bind(QHostAddress::AnyIPv4, audioPort_)) {
        delete sock_;
        sock_ = nullptr;
        return false;
    }
    if (selftest_) return true;                  // no capture under the harness
    rec_ = new QProcess(this);
    // Pulse-layer capture (parec -> raw s16 stdout), not pw-record:
    // live-measured that native capture reads sink MONITORS ~22 dB low
    // (clip playback arrived at the radio as ±6 of the 8-bit range) while
    // the pulse layer reads them at unity — same family as the native
    // playback wedge. --latency-msec keeps the chunks small; the pacer
    // below smooths whatever jitter remains.
    QStringList args{"--format=s16le", "--rate=14026", "--channels=1",
                     "--latency-msec=20"};
    const QString src = source.trimmed();
    // Pinned: with the named device gone PipeWire hands over the default mic
    // instead (test-found) and the room would go on the air.
    if (!src.isEmpty()) args << "-d" << src
                             << "--property=node.dont-reconnect=true"
                             << "--property=node.dont-fallback=true";
    connect(rec_, &QProcess::readyReadStandardOutput, this,
            &TripAudio::onCapture);
    rec_->start("parec", args);
    if (!rec_->waitForStarted(1500)) {
        rec_->deleteLater();
        rec_ = nullptr;                          // no capture: keyed, but silent
    }
    // Pace packets out at the audio rate. The radio's transmit buffer needs a
    // STEADY ~55 pkt/s; dumping each capture burst onto the wire immediately
    // floods then starves it (gated/"dashed" TX audio). onCapture only fills
    // acc_; this timer drains it on a real-time schedule.
    paced_ = 0;
    streaming_ = false;
    clock_.start();
    pacer_ = new QTimer(this);
    pacer_->setInterval(4);
    connect(pacer_, &QTimer::timeout, this, &TripAudio::drain);
    pacer_->start();
    return true;
}

void TripAudio::stop() {
    if (pacer_) {
        pacer_->stop();
        pacer_->deleteLater();
        pacer_ = nullptr;
    }
    if (rec_) {
        rec_->terminate();
        rec_->waitForFinished(500);
        rec_->deleteLater();
        rec_ = nullptr;
    }
    if (sock_) {
        sock_->deleteLater();
        sock_ = nullptr;
    }
    acc_.clear();
    if (selftest_)
        fprintf(stderr, "[trip] %llu audio pkts sent\n",
                static_cast<unsigned long long>(pkts_));
}

void TripAudio::decimate(const QByteArray& pcm) {
    half_ += pcm;
    const auto* s = reinterpret_cast<const uchar*>(half_.constData());
    const qsizetype n = half_.size() / 2;
    for (qsizetype i = 0; i < n; ++i)
        hist_.push_back(float(int16_t(s[2 * i] | (s[2 * i + 1] << 8))));
    half_.remove(0, n * 2);
    size_t at = 0;
    for (; at + kTaps <= hist_.size(); at += 2) {
        float y = 0.f;
        for (size_t k = 0; k < kTaps; ++k) y += hist_[at + k] * taps_[k];
        const auto v = int16_t(std::clamp(int(std::lround(y)), -32768, 32767));
        acc_.append(char(v & 0xff));
        acc_.append(char((v >> 8) & 0xff));
    }
    hist_.erase(hist_.begin(), hist_.begin() + qsizetype(at));
}

void TripAudio::onCapture() {
    if (!rec_) return;
    decimate(rec_->readAllStandardOutput());     // buffer only; drain() sends
    // Cap latency: if capture ran ahead (bursty delivery), don't let the
    // backlog grow past ~0.5 s of audio — drop oldest whole packets.
    const int cap = kSampleRate * 2 / 2;         // 0.5 s of s16 mono
    if (acc_.size() > cap) acc_.remove(0, (acc_.size() - cap) & ~255);
}

// Emit packets on a real-time schedule: the number that SHOULD have gone out
// by now is elapsed * rate / samplesPerPkt. Send until caught up (or the
// buffer runs dry), so bursty capture becomes a steady ~55 pkt/s stream.
void TripAudio::drain() {
    if (!sock_) return;
    // Jitter buffer: build ~120 ms of cushion before the first packet (and
    // after any underrun), so brief pw-record delivery stalls don't starve
    // the radio's transmit buffer — the cause of the residual chops.
    constexpr int kPrebuffer = kSampleRate * 2 * 120 / 1000;   // ~120 ms s16
    if (!streaming_) {
        if (acc_.size() < kPrebuffer) return;
        streaming_ = true;
        clock_.restart();
        paced_ = 0;
    }
    const qint64 ns = clock_.nsecsElapsed();
    const quint64 due =
        quint64(ns * kSampleRate / (qint64(kSamplesPerPkt) * 1000000000LL));
    int guard = 0;                               // cap catch-up per tick
    while (paced_ < due && acc_.size() >= 256 && guard++ < 3) {
        const QByteArray pkt = packetize(counter_, acc_.constData(), gain_);
        sock_->writeDatagram(pkt, QHostAddress(host_), audioPort_);
        acc_.remove(0, 256);
        ++paced_;
        ++pkts_;
    }
    // Underrun: behind schedule but the buffer's dry. Forfeit the missed
    // slots (accept a tiny gap) rather than bursting to catch up later.
    if (paced_ < due && acc_.size() < 256) paced_ = due;
}

} // namespace ttc
