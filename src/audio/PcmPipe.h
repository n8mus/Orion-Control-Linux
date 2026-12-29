// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <memory>

namespace ttc {

// s16le mono PCM into a PipeWire sink through pacat (the pulse layer, like
// RipAudio). For streams the console makes itself: the CW sidetone and the
// receive audio copy WSJT-X records from.
class PcmPipe {
public:
    ~PcmPipe() { stop(); }

    // sink empty = the default output. pinned: the stream dies with its sink
    // instead of being moved to another one (a full-level digital copy must
    // never come out of the speakers).
    bool start(const QString& sink, int rateHz, int latencyMs, bool pinned = false) {
        stop();
        if (qEnvironmentVariableIsSet("TTC_SELFTEST")) return false;
        QStringList a{"--playback", "--raw", "--format=s16le", "--channels=1",
                      QString("--rate=%1").arg(rateHz),
                      QString("--latency-msec=%1").arg(latencyMs)};
        if (!sink.isEmpty()) a << "--device=" + sink;
        if (pinned) a << "--property=node.dont-reconnect=true"
                      << "--property=node.dont-fallback=true";
        p_ = std::make_unique<QProcess>();
        p_->start("pacat", a);
        if (!p_->waitForStarted(1500)) { p_.reset(); return false; }
        return true;
    }
    bool running() const { return p_ && p_->state() == QProcess::Running; }
    void write(const QByteArray& pcm) { if (running()) p_->write(pcm); }
    void stop() {                                 // silence now
        if (!p_) return;
        p_->kill();
        p_->waitForFinished(300);
        p_.reset();
    }

private:
    std::unique_ptr<QProcess> p_;
};

} // namespace ttc
