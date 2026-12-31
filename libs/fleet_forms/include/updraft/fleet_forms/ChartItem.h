// +--------------------------------------------------------------------------------------------------+
// | File:        ChartItem.h                                                                         |
// | Description: A small line of one figure over time.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/TimeSample.h"

#include <QJsonArray>
#include <QVector>

#include <QColor>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// A small line of one figure over time. `summary` says it in words, for who can't see it.
class UPDRAFT_FLEET_FORMS_EXPORT ChartItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Chart)
    Q_PROPERTY(QVariantList points READ points WRITE setPoints NOTIFY changed FINAL) // [{when, value}], when in ms
    Q_PROPERTY(QString name MEMBER m_name NOTIFY changed FINAL)
    Q_PROPERTY(QString unit MEMBER m_unit NOTIFY changed FINAL)
    Q_PROPERTY(double low MEMBER m_low NOTIFY changed FINAL)
    Q_PROPERTY(double high MEMBER m_high NOTIFY changed FINAL) // not above low = as the figures need
    Q_PROPERTY(double gap MEMBER m_gap NOTIFY changed FINAL) // seconds without a figure that end the line; 0 = none do
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY changed FINAL)
    Q_PROPERTY(QColor floor MEMBER m_floor NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)
public:
    explicit ChartItem(QQuickItem* parent = nullptr);
    static QVariantList pointsOf(const QJsonArray& history); // {ts, value} as the server sends them
    static QVariantList pointsOf(const QVector<TimeSample>& samples);

    QVariantList points() const { return m_points; }

    void setPoints(const QVariantList& points);
    QString summary() const;
    Q_INVOKABLE QString textAt(double x) const; // the figure nearest to x, and when
    void paint(QPainter* p) override;
signals:
    void changed();

private:
    struct Point
    {
        double when;
        double value;
    };

    QString valueText(double v) const;
    std::pair<double, double> scale() const;
    QPointF at(int i) const;
    void stretch(QPainter* p, int first, int last) const;
    QVariantList m_points;
    QList<Point> m_at;
    QString m_name;
    QString m_unit;
    double m_low = 0;
    double m_high = 0;
    double m_gap = 0;
    QColor m_color;
    QColor m_floor;
};

} // namespace updraft::fleet_ui
