#include "updraft/fleet_ui/Sparkline.h"
#include "updraft/ui_style/Theme.h"

#include <QHelpEvent>
#include <QJsonObject>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace updraft::fleet_ui {

Sparkline::Sparkline(const QString &name, const QString &unit, QWidget *parent) : QWidget(parent), m_name(name), m_unit(unit)
{
    setAccessibleName(name);
    setAccessibleDescription(summary());
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
}

QString Sparkline::valueText(double v) const
{
    return QLocale().toString(v, 'f', std::abs(v) >= 100 || v == std::round(v) ? 0 : 1) + m_unit;
}

QString Sparkline::summary() const
{
    if (m_samples.isEmpty()) return QStringLiteral("%1: no samples yet").arg(m_name);
    const auto [lo, hi] = std::minmax_element(m_samples.begin(), m_samples.end(), [](const Sample &a, const Sample &b) { return a.value < b.value; });
    return QStringLiteral("%1: now %2, lowest %3, highest %4 over %5 samples")
        .arg(m_name, valueText(m_samples.last().value), valueText(lo->value), valueText(hi->value)).arg(m_samples.size());
}

void Sparkline::setSamples(const QVector<Sample> &samples)
{
    m_samples = samples;
    setAccessibleDescription(summary());
    update();
}

void Sparkline::setSamplesFromJson(const QJsonArray &points)
{
    QVector<Sample> samples;
    for (const QJsonValue &v : points) {
        const QJsonObject p = v.toObject();
        if (!p.value(u"value").isDouble()) continue;
        samples.append({QDateTime::fromString(p.value(u"ts").toString(), Qt::ISODate), p.value(u"value").toDouble()});
    }
    setSamples(samples);
}

void Sparkline::setRange(double low, double high)
{
    m_low = low;
    m_high = high;
    update();
}

void Sparkline::setLongestGap(qint64 seconds)
{
    m_gap = seconds;
    update();
}

double Sparkline::across(int index) const
{
    if (m_samples.size() < 2) return 1;
    const qint64 whole = m_samples.first().when.secsTo(m_samples.last().when);
    if (m_gap > 0 && whole > 0) return double(m_samples.first().when.secsTo(m_samples[index].when)) / double(whole);
    return index / double(m_samples.size() - 1);
}

QRectF Sparkline::plot() const { return QRectF(rect()).adjusted(4, 5, -6, -5); }

QPointF Sparkline::pointAt(int index) const
{
    const QRectF r = plot();
    double lo = m_low, hi = m_high;
    if (hi <= lo) {
        const auto [mn, mx] = std::minmax_element(m_samples.begin(), m_samples.end(), [](const Sample &a, const Sample &b) { return a.value < b.value; });
        lo = mn->value;
        hi = mx->value;
        if (hi - lo < 1e-9) { lo -= 1; hi += 1; }   // a flat line sits in the middle
    }
    const double x = r.left() + r.width() * across(index);
    const double t = std::clamp((m_samples[index].value - lo) / (hi - lo), 0.0, 1.0);
    return {x, r.bottom() - t * r.height()};
}

int Sparkline::nearestIndex(int x) const
{
    if (m_samples.isEmpty()) return -1;
    int best = 0;
    for (int i = 1; i < m_samples.size(); ++i)
        if (std::abs(pointAt(i).x() - x) < std::abs(pointAt(best).x() - x)) best = i;
    return best;
}

void Sparkline::paintStretch(QPainter &p, int first, int last, const QColor &accent) const
{
    const double floor = plot().bottom() + 2;
    QPainterPath line(pointAt(first));
    for (int i = first + 1; i <= last; ++i) line.lineTo(pointAt(i));
    QPainterPath area = line;
    area.lineTo(pointAt(last).x(), floor);
    area.lineTo(pointAt(first).x(), floor);
    area.closeSubpath();
    QColor fill = accent;
    fill.setAlphaF(0.16);
    p.fillPath(area, fill);
    p.setPen(QPen(accent, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    if (first == last) p.drawPoint(pointAt(first));
    else p.drawPath(line);
}

void Sparkline::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = plot();
    p.setPen(QPen(ui_style::hairline(palette()), 1));
    p.drawLine(QPointF(r.left(), r.bottom() + 2), QPointF(r.right(), r.bottom() + 2));
    if (m_samples.isEmpty()) {
        p.setPen(ui_style::mutedText(palette()));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No samples yet"));
        return;
    }
    const QColor accent = ui_style::toneColor(ui_style::Tone::Accent, palette());
    int first = 0;
    for (int i = 1; i <= m_samples.size(); ++i) {
        const bool goesOn = i < m_samples.size() && (m_gap <= 0 || m_samples[i - 1].when.secsTo(m_samples[i].when) <= m_gap);
        if (goesOn) continue;
        paintStretch(p, first, i - 1, accent);
        first = i;
    }
    p.setPen(Qt::NoPen);
    p.setBrush(accent);
    p.drawEllipse(pointAt(m_samples.size() - 1), 2.8, 2.8);   // now
}

bool Sparkline::event(QEvent *e)
{
    if (e->type() != QEvent::ToolTip) return QWidget::event(e);
    const auto *help = static_cast<QHelpEvent *>(e);
    const int i = nearestIndex(help->pos().x());
    if (i < 0) { QToolTip::hideText(); return true; }
    const Sample &s = m_samples[i];
    QToolTip::showText(help->globalPos(), m_gap > 0 ? QStringLiteral("%1 on %2").arg(valueText(s.value), s.when.date().toString(Qt::ISODate))
                                               : QStringLiteral("%1 at %2").arg(valueText(s.value), QLocale().toString(s.when.toLocalTime(), QLocale::ShortFormat)), this);
    return true;
}

} // namespace updraft::fleet_ui
