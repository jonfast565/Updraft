#include "updraft/fleet_ui/VersionBar.h"
#include "updraft/ui_style/Theme.h"

#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include "updraft/qt_convert/QtVersion.h"

namespace updraft::fleet_ui {

VersionBar::VersionBar(QWidget *parent) : QWidget(parent)
{
    setAccessibleName(QStringLiteral("Version distribution"));
}

void VersionBar::setSegments(QList<Segment> segments)
{
    segments.removeIf([](const Segment &s) { return s.machines <= 0; });
    std::sort(segments.begin(), segments.end(), [](const Segment &a, const Segment &b) {
        const auto va = QtVersion::parse(a.version), vb = QtVersion::parse(b.version);
        if (va && vb) return *va > *vb;
        return va.has_value() > vb.has_value();   // unparseable ("(none)") last
    });
    m_segments = std::move(segments);
    setAccessibleDescription(summary());
    updateGeometry();
    update();
}

QString VersionBar::summary() const
{
    QStringList parts;
    for (const Segment &s : m_segments) parts << QStringLiteral("%1 on %2").arg(s.version).arg(s.machines);
    return parts.isEmpty() ? QStringLiteral("No machines") : parts.join(QStringLiteral(", "));
}

QList<QRectF> VersionBar::layout(const QList<int> &counts, const QRectF &bar, qreal gap)
{
    qreal total = 0;
    for (int c : counts) total += c;
    QList<QRectF> out;
    if (total <= 0 || counts.isEmpty()) return out;
    const qreal usable = bar.width() - gap * (counts.size() - 1);
    qreal x = bar.left();
    for (int c : counts) {
        const qreal w = std::max<qreal>(3, usable * c / total);
        out << QRectF(x, bar.top(), w, bar.height());
        x += w + gap;
    }
    return out;
}

QColor VersionBar::colorFor(int index) const
{
    if (index == 0) return QColor(0x25, 0x7d, 0xe0);
    const QPalette &p = palette();
    const qreal t = std::min<qreal>(0.55, 0.28 + 0.12 * (index - 1));
    return ui_style::mix(p.color(QPalette::Window), p.color(QPalette::WindowText), t);
}

void VersionBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF bar(0, 2, width(), 14);
    QList<int> counts;
    for (const Segment &s : m_segments) counts << s.machines;
    const QList<QRectF> rects = layout(counts, bar);
    for (int i = 0; i < rects.size(); ++i) {
        QPainterPath path;
        path.addRoundedRect(rects[i], 3, 3);
        p.fillPath(path, colorFor(i));
    }
    qreal x = 0;
    const int y = 34;
    for (int i = 0; i < m_segments.size(); ++i) {
        p.fillRect(QRectF(x, y - 9, 9, 9), colorFor(i));
        x += 14;
        const QString text = QStringLiteral("%1 · %2").arg(m_segments[i].version).arg(m_segments[i].machines);
        p.setPen(ui_style::mutedText(palette()));
        p.drawText(QPointF(x, y), text);
        x += fontMetrics().horizontalAdvance(text) + 14;
        if (x > width()) break;
    }
}

} // namespace updraft::fleet_ui
