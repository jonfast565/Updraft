#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Theme.h"

#include <QApplication>
#include <QIconEngine>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QTransform>

#include <cmath>

namespace updraft::ui_style {

namespace {

// An arc around (cx, cy) with radius r from `start` degrees (counter-clockwise from 3 o'clock) sweeping `sweep`.
void arc(QPainterPath &p, qreal cx, qreal cy, qreal r, qreal start, qreal sweep)
{
    const QRectF box(cx - r, cy - r, 2 * r, 2 * r);
    p.arcMoveTo(box, start);
    p.arcTo(box, start, sweep);
}
QPointF onCircle(qreal cx, qreal cy, qreal r, qreal deg)
{
    const qreal a = qDegreesToRadians(deg);
    return {cx + r * std::cos(a), cy - r * std::sin(a)};
}
void poly(QPainterPath &p, std::initializer_list<QPointF> pts, bool close = false)
{
    auto it = pts.begin();
    p.moveTo(*it++);
    for (; it != pts.end(); ++it) p.lineTo(*it);
    if (close) p.closeSubpath();
}
void circle(QPainterPath &p, qreal cx, qreal cy, qreal r) { p.addEllipse(QPointF(cx, cy), r, r); }
void dot(QPainterPath &p, qreal x, qreal y, qreal r) { p.addRect(QRectF(x - r, y - r, 2 * r, 2 * r)); }

// Arrow head at the end of an arc: two short strokes from `tip`, along and across the tangent.
void arcHead(QPainterPath &p, qreal cx, qreal cy, qreal r, qreal deg, bool ccw)
{
    const QPointF tip = onCircle(cx, cy, r, deg);
    const qreal a = qDegreesToRadians(deg);
    // tangent in the direction of travel (screen coordinates: y down)
    const QPointF t = ccw ? QPointF(-std::sin(a), -std::cos(a)) : QPointF(std::sin(a), std::cos(a));
    const QPointF n(std::cos(a), -std::sin(a));   // outward normal
    const qreal L = 4.2;
    p.moveTo(tip - t * L + n * L * 0.15);
    p.lineTo(tip);
    p.lineTo(tip - t * L * 0.15 - n * L);
}

// Stroked outline and filled dots of a glyph, on a 24×24 grid.
struct Shape {
    QPainterPath stroke, fill;
};

Shape shapeFor(Glyph g)
{
    Shape s;
    QPainterPath &p = s.stroke;
    switch (g) {
    case Glyph::Update:
        poly(p, {{12, 3.5}, {12, 14.5}});
        poly(p, {{7.5, 10}, {12, 14.5}, {16.5, 10}});
        poly(p, {{4, 14.5}, {4, 19.8}, {20, 19.8}, {20, 14.5}});
        break;
    case Glyph::Rollback:
        arc(p, 12, 12.5, 7.5, 150, -290);
        arcHead(p, 12, 12.5, 7.5, 150, true);
        break;
    case Glyph::Refresh:   // the rollback arrow, mirrored: clockwise
        arc(p, 12, 12.5, 7.5, 150, -290);
        arcHead(p, 12, 12.5, 7.5, 150, true);
        p = QTransform(-1, 0, 0, 1, 24, 0).map(p);
        break;
    case Glyph::Channel:
        circle(p, 6.5, 5.5, 2.2);
        circle(p, 6.5, 18.5, 2.2);
        circle(p, 17.5, 7.5, 2.2);
        poly(p, {{6.5, 7.7}, {6.5, 16.3}});
        p.moveTo(17.5, 9.7);
        p.cubicTo(17.5, 14, 6.5, 12, 6.5, 16.3);
        break;
    case Glyph::Pause:
        poly(p, {{9, 6}, {9, 18}});
        poly(p, {{15, 6}, {15, 18}});
        break;
    case Glyph::Play:
        poly(p, {{8, 5.5}, {18.5, 12}, {8, 18.5}}, true);
        break;
    case Glyph::Cancel:
        poly(p, {{7, 7}, {17, 17}});
        poly(p, {{17, 7}, {7, 17}});
        break;
    case Glyph::Check:
        circle(p, 12, 12, 9);
        poly(p, {{8, 12.3}, {10.9, 15.2}, {16.2, 9.4}});
        break;
    case Glyph::Alert:
        poly(p, {{12, 3.8}, {21, 19.6}, {3, 19.6}}, true);
        poly(p, {{12, 9.6}, {12, 13.8}});
        dot(s.fill, 12, 16.6, 1.15);
        break;
    case Glyph::Info:
        circle(p, 12, 12, 9);
        poly(p, {{12, 11}, {12, 16.5}});
        dot(s.fill, 12, 7.8, 1.15);
        break;
    case Glyph::Package:
        poly(p, {{12, 3}, {20, 7.3}, {20, 16.7}, {12, 21}, {4, 16.7}, {4, 7.3}}, true);
        poly(p, {{4, 7.3}, {12, 11.8}, {20, 7.3}});
        poly(p, {{12, 11.8}, {12, 21}});
        poly(p, {{8, 5.2}, {16, 9.6}});
        break;
    case Glyph::Folder:
        poly(p, {{3, 6.5}, {3, 18.5}, {21, 18.5}, {21, 8.8}, {11.6, 8.8}, {9.6, 5.5}, {4, 5.5}}, true);
        break;
    case Glyph::Shield:
        p.moveTo(12, 3);
        p.lineTo(19.5, 5.8);
        p.lineTo(19.5, 11.5);
        p.cubicTo(19.5, 16, 16.2, 19.3, 12, 21);
        p.cubicTo(7.8, 19.3, 4.5, 16, 4.5, 11.5);
        p.lineTo(4.5, 5.8);
        p.closeSubpath();
        poly(p, {{8.8, 12}, {11.2, 14.4}, {15.4, 9.8}});
        break;
    case Glyph::Clock:
        circle(p, 12, 12, 9);
        poly(p, {{12, 7}, {12, 12}, {15.5, 14}});
        break;
    case Glyph::Activity:
        poly(p, {{3, 12}, {7, 12}, {9.8, 5}, {14.2, 19}, {17, 12}, {21, 12}});
        break;
    case Glyph::Window:
        p.addRect(QRectF(3.5, 4.5, 17, 15));
        poly(p, {{3.5, 9}, {20.5, 9}});
        dot(s.fill, 6.4, 6.8, 0.85);
        dot(s.fill, 9.0, 6.8, 0.85);
        break;
    case Glyph::Power:
        arc(p, 12, 13, 8, 120, 300);   // open at the top
        poly(p, {{12, 3}, {12, 12}});
        break;
    case Glyph::Details:
        poly(p, {{9, 6.5}, {20, 6.5}});
        poly(p, {{9, 12}, {20, 12}});
        poly(p, {{9, 17.5}, {20, 17.5}});
        dot(s.fill, 4.8, 6.5, 1.15);
        dot(s.fill, 4.8, 12, 1.15);
        dot(s.fill, 4.8, 17.5, 1.15);
        break;
    case Glyph::Computer:
        p.addRect(QRectF(3, 4, 18, 12.5));
        poly(p, {{12, 16.5}, {12, 20}});
        poly(p, {{8, 20}, {16, 20}});
        break;
    case Glyph::Overview:
        p.addRect(QRectF(4, 4, 6.5, 6.5));
        p.addRect(QRectF(13.5, 4, 6.5, 6.5));
        p.addRect(QRectF(4, 13.5, 6.5, 6.5));
        p.addRect(QRectF(13.5, 13.5, 6.5, 6.5));
        break;
    case Glyph::Rollout:
        poly(p, {{4, 7}, {10, 7}});
        poly(p, {{4, 12}, {15, 12}});
        poly(p, {{4, 17}, {20, 17}});
        poly(p, {{16.5, 8.5}, {20, 12}, {16.5, 15.5}});
        break;
    case Glyph::Settings:
        poly(p, {{4, 8}, {20, 8}});
        poly(p, {{4, 16}, {20, 16}});
        p.addEllipse(QPointF(9, 8), 2.4, 2.4);
        p.addEllipse(QPointF(15, 16), 2.4, 2.4);
        break;
    case Glyph::More:
        for (const qreal x : {5.5, 12.0, 18.5}) dot(s.fill, x, 12, 1.6);
        break;
    case Glyph::Down:
        poly(p, {{7, 10}, {12, 15}, {17, 10}});
        break;
    case Glyph::Search:
        circle(p, 10.5, 10.5, 6);
        poly(p, {{15, 15}, {20, 20}});
        break;
    case Glyph::Copy:
        p.addRect(QRectF(8.5, 8.5, 11.5, 11.5));
        poly(p, {{15.5, 5}, {15.5, 4}, {4, 4}, {4, 15.5}, {5, 15.5}});
        break;
    case Glyph::Tick:
        poly(p, {{5, 12.5}, {10, 17.5}, {19, 7.5}});
        break;
    case Glyph::Person:
        circle(p, 12, 8, 4);
        poly(p, {{4.5, 20}, {4.5, 16}, {19.5, 16}, {19.5, 20}});
        break;
    }
    return s;
}

void paintGlyph(QPainter &painter, Glyph g, const QRectF &rect, const QColor &color)
{
    const Shape s = shapeFor(g);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal k = std::min(rect.width(), rect.height()) / 24.0;
    painter.translate(rect.center() - QPointF(12 * k, 12 * k));
    painter.scale(k, k);
    // a little heavier when small, so 16 px icons do not look faint
    const qreal w = k < 0.8 ? 2.0 : 1.75;
    painter.setPen(QPen(color, w, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(s.stroke);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPath(s.fill);
    painter.restore();
}

class GlyphEngine : public QIconEngine {
public:
    GlyphEngine(Glyph g, QColor c) : m_g(g), m_color(c) {}
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        paintGlyph(*painter, m_g, rect, colorFor(mode));
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override { return scaledPixmap(size, mode, state, 1.0); }
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State, qreal scale) override
    {
        return glyphPixmap(m_g, std::min(size.width(), size.height()), colorFor(mode), scale);
    }
    QIconEngine *clone() const override { return new GlyphEngine(m_g, m_color); }
    QString key() const override { return QStringLiteral("updraft-glyph"); }

private:
    QColor colorFor(QIcon::Mode mode) const
    {
        const QPalette pal = QApplication::palette();
        QColor c = m_color.isValid() ? m_color : pal.color(QPalette::WindowText);
        if (mode == QIcon::Disabled) c.setAlphaF(0.35);
        else if (mode == QIcon::Selected && !m_color.isValid()) c = pal.color(QPalette::HighlightedText);
        return c;
    }
    Glyph m_g;
    QColor m_color;
};

const QColor kBrandA(0x3b, 0x82, 0xf6);   // blue-500
const QColor kBrandB(0x63, 0x66, 0xf1);   // indigo-500

// The arrow and air currents of the mark, white, in a 64×64 box.
void paintMarkGlyph(QPainter &p, qreal k, const QColor &ink)
{
    p.save();
    p.scale(k, k);
    p.setPen(QPen(ink, 5.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(32, 40), QPointF(32, 15));
    p.drawPolyline(QPolygonF{{21, 26}, {32, 15}, {43, 26}});
    QColor soft = ink;
    soft.setAlphaF(ink.alphaF() * 0.75);
    p.setPen(QPen(soft, 4.2, Qt::SolidLine, Qt::RoundCap));
    QPainterPath air;
    air.moveTo(16, 47);
    air.cubicTo(22, 43, 26, 51, 32, 47);
    air.cubicTo(38, 43, 42, 51, 48, 47);
    p.drawPath(air);
    p.restore();
}

} // namespace

QIcon icon(Glyph g, const QColor &color) { return QIcon(new GlyphEngine(g, color)); }

QPixmap glyphPixmap(Glyph g, int px, const QColor &color, qreal dpr)
{
    QPixmap pm(QSize(px, px) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    paintGlyph(p, g, QRectF(0, 0, px, px), color);
    return pm;
}

namespace {
const QColor kFleetA(0x14, 0xb8, 0xa6);   // teal-500
const QColor kFleetB(0x04, 0x78, 0x57);   // emerald-700

// The fleet mark swaps the air currents for three linked nodes: one up arrow over a group of machines.
void paintFleetGlyph(QPainter &p, qreal k, const QColor &ink)
{
    p.save();
    p.scale(k, k);
    p.setPen(QPen(ink, 5.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(32, 38), QPointF(32, 13));
    p.drawPolyline(QPolygonF{{21, 24}, {32, 13}, {43, 24}});
    QColor soft = ink;
    soft.setAlphaF(ink.alphaF() * 0.8);
    p.setPen(QPen(soft, 3.2, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(19, 49), QPointF(45, 49));
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    for (qreal x : {19.0, 32.0, 45.0}) p.drawEllipse(QPointF(x, 49), 4.6, 4.6);
    p.restore();
}

const QColor kPackagerA(0xf5, 0x9e, 0x0b);   // amber-500
const QColor kPackagerB(0xc2, 0x41, 0x0c);   // orange-700

// The packager's mark: the up arrow leaving an open box.
void paintPackagerGlyph(QPainter &p, qreal k, const QColor &ink)
{
    p.save();
    p.scale(k, k);
    p.setPen(QPen(ink, 5.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(32, 38), QPointF(32, 13));
    p.drawPolyline(QPolygonF{{21, 24}, {32, 13}, {43, 24}});
    QColor soft = ink;
    soft.setAlphaF(ink.alphaF() * 0.8);
    p.setPen(QPen(soft, 4.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(QPolygonF{{16, 36}, {16, 50}, {48, 50}, {48, 36}});
    p.restore();
}

const QColor kIdeA(0xa8, 0x55, 0xf7);   // purple-500
const QColor kIdeB(0x6d, 0x28, 0xd9);   // violet-700

// The IDE's mark: the up arrow between angle brackets.
void paintIdeGlyph(QPainter &p, qreal k, const QColor &ink)
{
    p.save();
    p.scale(k, k);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ink, 5.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(QPointF(32, 46), QPointF(32, 20));
    p.drawPolyline(QPolygonF{{25, 27}, {32, 20}, {39, 27}});
    QColor soft = ink;
    soft.setAlphaF(ink.alphaF() * 0.8);
    p.setPen(QPen(soft, 4.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(QPolygonF{{19, 22}, {10, 33}, {19, 44}});
    p.drawPolyline(QPolygonF{{45, 22}, {54, 33}, {45, 44}});
    p.restore();
}

QPixmap paintTile(int px, qreal dpr, const QColor &a, const QColor &b, void (*glyph)(QPainter &, qreal, const QColor &))
{
    QPixmap pm(QSize(px, px) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal k = px / 64.0;
    const QRectF box(2 * k, 2 * k, 60 * k, 60 * k);
    QLinearGradient bg(box.topLeft(), box.bottomRight());
    bg.setColorAt(0, a);
    bg.setColorAt(1, b);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(box, 14 * k, 14 * k);
    // soft top light, as on a glass tile
    QLinearGradient shine(box.topLeft(), QPointF(box.left(), box.center().y()));
    shine.setColorAt(0, QColor(255, 255, 255, 60));
    shine.setColorAt(1, QColor(255, 255, 255, 0));
    p.setBrush(shine);
    p.drawRoundedRect(box, 14 * k, 14 * k);
    glyph(p, k, Qt::white);
    return pm;
}
} // namespace

QPixmap brandMark(int px, qreal dpr) { return paintTile(px, dpr, kBrandA, kBrandB, paintMarkGlyph); }
QPixmap fleetMark(int px, qreal dpr) { return paintTile(px, dpr, kFleetA, kFleetB, paintFleetGlyph); }
QPixmap packagerMark(int px, qreal dpr) { return paintTile(px, dpr, kPackagerA, kPackagerB, paintPackagerGlyph); }
QPixmap ideMark(int px, qreal dpr) { return paintTile(px, dpr, kIdeA, kIdeB, paintIdeGlyph); }

QIcon brandIcon()
{
    QIcon i;
    for (int s : {16, 24, 32, 48, 64, 128, 256}) i.addPixmap(brandMark(s));
    return i;
}

QIcon fleetIcon()
{
    QIcon i;
    for (int s : {16, 24, 32, 48, 64, 128, 256}) i.addPixmap(fleetMark(s));
    return i;
}

QIcon packagerIcon()
{
    QIcon i;
    for (int s : {16, 24, 32, 48, 64, 128, 256}) i.addPixmap(packagerMark(s));
    return i;
}

QIcon ideIcon()
{
    QIcon i;
    for (int s : {16, 24, 32, 48, 64, 128, 256}) i.addPixmap(ideMark(s));
    return i;
}

QPixmap installerMark(int px, qreal dpr, const QColor &base)
{
    QPixmap pm(QSize(px, px) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal k = px / 64.0;
    const QRectF box(2 * k, 2 * k, 60 * k, 60 * k);
    QLinearGradient bg(box.topLeft(), box.bottomRight());
    bg.setColorAt(0, base.isValid() ? base.lighter(118) : QColor(0x64, 0x74, 0x8b));   // slate-500
    bg.setColorAt(1, base.isValid() ? base.darker(135) : QColor(0x33, 0x41, 0x55));    // slate-700
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(box, 14 * k, 14 * k);
    paintGlyph(p, Glyph::Package, box.adjusted(13 * k, 13 * k, -13 * k, -13 * k), Qt::white);
    return pm;
}

QIcon installerIcon()
{
    QIcon i;
    for (int s : {16, 24, 32, 48, 64, 128, 256}) i.addPixmap(installerMark(s));
    return i;
}

QPixmap wizardWatermark(QSize size, int tone, qreal dpr, const QColor &base)
{
    QPixmap pm(size * dpr);
    pm.setDevicePixelRatio(dpr);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r(QPointF(0, 0), QSizeF(size));
    QColor top, bottom;
    switch (tone) {
    case 1: top = QColor(0x05, 0x96, 0x69); bottom = QColor(0x0e, 0x74, 0x90); break;   // emerald → cyan
    case 2: top = QColor(0xb9, 0x1c, 0x1c); bottom = QColor(0x7c, 0x2d, 0x12); break;   // red → amber-brown
    default:
        if (base.isValid()) { top = base; bottom = base.darker(190); }
        else { top = QColor(0x47, 0x55, 0x69); bottom = QColor(0x1e, 0x29, 0x3b); }   // slate-600 → slate-800
        break;
    }
    QLinearGradient bg(r.topLeft(), r.bottomRight());
    bg.setColorAt(0, top);
    bg.setColorAt(1, bottom);
    p.fillRect(r, bg);
    // a glow behind the emblem
    const QPointF c(r.center().x(), r.height() * 0.36);
    QRadialGradient glow(c, r.width() * 0.75);
    glow.setColorAt(0, QColor(255, 255, 255, 70));
    glow.setColorAt(1, QColor(255, 255, 255, 0));
    p.fillRect(r, glow);
    // rising air currents
    for (int i = 0; i < 7; ++i) {
        QPainterPath w;
        const qreal y = r.height() * (0.62 + i * 0.06);
        w.moveTo(-10, y);
        w.cubicTo(r.width() * 0.3, y - 26, r.width() * 0.6, y + 18, r.width() + 10, y - 22 - i * 3);
        p.setPen(QPen(QColor(255, 255, 255, 34 - i * 3), 1.6));
        p.drawPath(w);
    }
    // emblem: a frosted tile with a package (or a check / alert for the finish page)
    const qreal e = std::min(r.width() * 0.52, 96.0);
    const QRectF tile(c.x() - e / 2, c.y() - e / 2, e, e);
    p.setPen(QPen(QColor(255, 255, 255, 90), 1.2));
    p.setBrush(QColor(255, 255, 255, 38));
    p.drawRoundedRect(tile, e * 0.24, e * 0.24);
    const Glyph emblem = tone == 1 ? Glyph::Check : tone == 2 ? Glyph::Alert : Glyph::Package;
    paintGlyph(p, emblem, tile.adjusted(e * 0.2, e * 0.2, -e * 0.2, -e * 0.2), Qt::white);
    return pm;
}

QPixmap coverImage(const QPixmap &src, QSize size, int tone, qreal dpr)
{
    QPixmap pm(size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing);
    const QSizeF want(size);
    const QSizeF s = QSizeF(src.size()).scaled(want, Qt::KeepAspectRatioByExpanding);
    p.drawPixmap(QRectF(QPointF((want.width() - s.width()) / 2, (want.height() - s.height()) / 2), s), src, QRectF(src.rect()));
    if (tone == 1 || tone == 2) {   // result badge, bottom left
        const qreal d = 40;
        const QRectF badge(14, want.height() - d - 14, d, d);
        p.setPen(QPen(QColor(255, 255, 255, 230), 2));
        p.setBrush(tone == 1 ? QColor(0x05, 0x96, 0x69) : QColor(0xb9, 0x1c, 0x1c));
        p.drawEllipse(badge);
        paintGlyph(p, tone == 1 ? Glyph::Check : Glyph::Alert, badge.adjusted(8, 8, -8, -8), Qt::white);
    }
    return pm;
}

} // namespace updraft::ui_style
