// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QColor>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QString>
#include <QWidget>
#include <algorithm>
#include <functional>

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

    // Called with the index of the character under a left click.
    void onClick(std::function<void(int)> f) {
        click_ = std::move(f);
        setCursor(Qt::PointingHandCursor);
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
        int x = left();
        const int y = (height() - fm.height()) / 2 + fm.ascent();
        forEachCell(text_, fm, digit, [&](int, const QString& c, int cell) {
            p.drawText(x + (cell - fm.horizontalAdvance(c)) / 2, y, c);
            x += cell;
        });
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (!click_ || e->button() != Qt::LeftButton) return QWidget::mousePressEvent(e);
        const QFontMetrics fm(fontAt(px_));
        int x = left(), hit = 0;
        forEachCell(text_, fm, digitWidth(fm), [&](int i, const QString&, int cell) {
            if (e->position().x() >= x) hit = i;
            x += cell;
        });
        click_(hit);
    }

private:
    // Whole characters: the rain and lightning-cloud icons are two QChars each.
    template <class F>
    static void forEachCell(const QString& t, const QFontMetrics& fm, int digit, F f) {
        for (int i = 0; i < t.size();) {
            const int n = t[i].isHighSurrogate() && i + 1 < t.size() ? 2 : 1;
            const QString c = t.mid(i, n);
            f(i, c, c[0].isDigit() ? digit : fm.horizontalAdvance(c));
            i += n;
        }
    }
    int left() const { return (width() - sizeAt(px_).width()) / 2; }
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
        int w = 0;
        forEachCell(t, fm, digitWidth(fm), [&w](int, const QString&, int cell) { w += cell; });
        return {w, fm.height()};
    }

    QString text_;
    QColor color_;
    int px_ = 12;
    std::function<void(int)> click_;
};

} // namespace ttc
