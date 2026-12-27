#include "updraft/fleet_ui/ChartItem.h"

#include <QDateTime>
#include <QJsonObject>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace updraft::fleet_ui
{

ChartItem::ChartItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setImplicitSize(160, 28);
    setAntialiasing(true);
    connect(this, &ChartItem::changed, this,
            [this]
            {
                update();
            });
}

QVariantList ChartItem::pointsOf(const QJsonArray& history)
{
    QVector<TimeSample> samples;

    for (const QJsonValue& v : history)
    {
        const QJsonObject p = v.toObject();
        const QDateTime when = QDateTime::fromString(p.value(u"ts").toString(), Qt::ISODate);
        if (p.value(u"value").isDouble() && when.isValid())
        {
            samples.append({ when, p.value(u"value").toDouble() });
        }
    }

    return pointsOf(samples);
}

QVariantList ChartItem::pointsOf(const QVector<TimeSample>& samples)
{
    QVariantList out;

    for (const auto& s : samples)
    {
        out << QVariantMap
        {
            {
                QStringLiteral("when"),
                double(s.when.toMSecsSinceEpoch())
            },
            {
                QStringLiteral("value"),
                s.value
            }
        };
    }

    return out;
}

void ChartItem::setPoints(const QVariantList& points)
{
    m_points = points;
    m_at.clear();

    for (const QVariant& v : points)
    {
        m_at << Point
        {
            v.toMap().value(QStringLiteral("when")).toDouble() / 1000,
            v.toMap().value(QStringLiteral("value")).toDouble()
        };
    }

    emit changed();
}

QString ChartItem::valueText(double v) const
{
    return QLocale().toString(v, 'f', std::abs(v) >= 100 || v == std::round(v) ? 0 : 1) + m_unit;
}

QString ChartItem::summary() const
{
    if (m_at.isEmpty())
    {
        return tr("%1: nothing yet").arg(m_name);
    }

    const auto [lo, hi] = std::minmax_element(m_at.begin(), m_at.end(),
                                              [](const Point& a, const Point& b)
                                              {
                                                  return a.value < b.value;
                                              });
    return tr("%1: now %2, lowest %3, highest %4")
        .arg(m_name, valueText(m_at.last().value), valueText(lo->value), valueText(hi->value));
}

std::pair<double, double> ChartItem::scale() const
{
    if (m_high > m_low)
    {
        return { m_low, m_high };
    }

    const auto [lo, hi] = std::minmax_element(m_at.begin(), m_at.end(),
                                              [](const Point& a, const Point& b)
                                              {
                                                  return a.value < b.value;
                                              });
    return hi->value - lo->value < 1e-9 ? std::pair(lo->value - 1, hi->value + 1)
                                        : std::pair(lo->value, hi->value); // a flat line sits in the middle
}

QPointF ChartItem::at(int i) const
{
    const QRectF r = QRectF(0, 0, width(), height()).adjusted(1, 3, -4, -3);
    const auto [lo, hi] = scale();
    const double whole = m_at.last().when - m_at.first().when;
    const double x = whole > 0 ? (m_at[i].when - m_at.first().when) / whole : 1;
    return
    {
        r.left() + r.width() * x, r.bottom() - r.height() * std::clamp((m_at[i].value - lo) / (hi - lo), 0.0, 1.0)
    };
}

QString ChartItem::textAt(double x) const
{
    if (m_at.isEmpty())
    {
        return {};
    }

    int best = 0;

    for (int i = 1; i < m_at.size(); ++i)
    {
        if (std::abs(at(i).x() - x) < std::abs(at(best).x() - x))
        {
            best = i;
        }
    }

    const QDateTime when = QDateTime::fromMSecsSinceEpoch(qint64(m_at[best].when * 1000));
    return tr("%1 on %2")
        .arg(valueText(m_at[best].value), m_gap > 0 ? QLocale().toString(when.toUTC().date(), QLocale::ShortFormat)
                                                    : QLocale().toString(when, QLocale::ShortFormat));
}

void ChartItem::stretch(QPainter* p, int first, int last) const
{
    QPainterPath line(at(first));

    for (int i = first + 1; i <= last; ++i)
    {
        line.lineTo(at(i));
    }

    QPainterPath area = line;
    area.lineTo(at(last).x(), height() - 1);
    area.lineTo(at(first).x(), height() - 1);
    area.closeSubpath();
    QColor fill = m_color;
    fill.setAlphaF(0.14f);
    p->fillPath(area, fill);
    p->setPen(QPen(m_color, 1.5, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));

    if (first == last)
    {
        p->drawPoint(at(first));
    }
    else
    {
        p->strokePath(line, p->pen());
    }
}

void ChartItem::paint(QPainter* p)
{
    p->setPen(QPen(m_floor, 1));
    p->drawLine(QPointF(0, height() - 0.5), QPointF(width(), height() - 0.5));

    if (m_at.isEmpty())
    {
        return;
    }

    int first = 0;
    for (int i = 1; i <= m_at.size(); ++i)
    {
        if (i < m_at.size() && (m_gap <= 0 || m_at[i].when - m_at[i - 1].when <= m_gap))
        {
            continue;
        }

        stretch(p, first, i - 1);
        first = i;
    }

    const QPointF end = at(int(m_at.size()) - 1);
    p->fillRect(QRectF(end.x() - 2, end.y() - 2, 4, 4), m_color); // now
}

} // namespace updraft::fleet_ui
