// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QColor>
#include <QFontMetrics>
#include <QPainter>
#include <QString>
#include <QWidget>
#include <algorithm>

namespace ttc {

// One centered line of bold text whose digits all take the same width. In a
// proportional font a "1" is narrower than a "2", so a plain centered label
// shifts sideways as the seconds tick (live-found 2026-12-25).
class ClockText : public QWidget {
public:
    using QWidget::QWidget;

    void setText(const QString& t) {
        if (t == text_) return;
        const bool resize = lineSize(t, px_) != lineSize(text_, px_);
        text_ = t;
        if (resize) updateGeometry();
        update();
    }
    void setLook(const QColor& color, int px) {
        color_ = color;
        px_ = px;
        updateGeometry();
        update();
    }

    bool isEmpty() const { return text_.isEmpty(); }
    QSize sizeAt(int px) const { return lineSize(text_, px); }
    QSize sizeHint() const override { return sizeAt(px_); }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const QFont f = fontAt(px_);
        p.setFont(f);
        p.setPen(color_);
        const QFontMetrics fm(f);
        const int digit = digitWidth(fm);
        int x = (width() - sizeAt(px_).width()) / 2;
        const int y = (height() - fm.height()) / 2 + fm.ascent();
        for (const QChar c : text_) {
            const int own = fm.horizontalAdvance(c);
            const int cell = c.isDigit() ? digit : own;
            p.drawText(x + (cell - own) / 2, y, QString(c));
            x += cell;
        }
    }

private:
    QFont fontAt(int px) const {
        QFont f = font();
        f.setPixelSize(px);
        f.setBold(true);
        return f;
    }
    static int digitWidth(const QFontMetrics& fm) {
        int w = 0;
        for (char c = '0'; c <= '9'; ++c) w = std::max(w, fm.horizontalAdvance(QLatin1Char(c)));
        return w;
    }
    QSize lineSize(const QString& t, int px) const {
        const QFontMetrics fm(fontAt(px));
        const int digit = digitWidth(fm);
        int w = 0;
        for (const QChar c : t) w += c.isDigit() ? digit : fm.horizontalAdvance(c);
        return {w, fm.height()};
    }

    QString text_;
    QColor color_;
    int px_ = 12;
};

} // namespace ttc
