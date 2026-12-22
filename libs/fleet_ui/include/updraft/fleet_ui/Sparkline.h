#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QDateTime>
#include <QJsonArray>
#include <QVector>
#include <QWidget>

class QPainter;

namespace updraft::fleet_ui {

// A small line chart of one metric over time, drawn with the theme's accent. The accessible description states the
// latest, lowest and highest values in words; hovering a point shows its value and time.
class UPDRAFT_FLEET_UI_EXPORT Sparkline : public QWidget {
    Q_OBJECT
public:
    struct Sample {
        QDateTime when;
        double value = 0;
    };
    // `name` is the accessible name ("CPU history"); `unit` follows each value in text ("%", " GB").
    Sparkline(const QString &name, const QString &unit, QWidget *parent = nullptr);
    void setSamples(const QVector<Sample> &samples);
    void setSamplesFromJson(const QJsonArray &points);   // GET /admin/machines/<id>?history= "points": {ts, value}
    void setRange(double low, double high);              // a fixed scale (0..100); high <= low = fit the data
    // Places samples by their time instead of evenly, and draws no line over a gap longer than this (days without a value).
    void setLongestGap(qint64 seconds);
    const QVector<Sample> &samples() const { return m_samples; }
    QString summary() const;                              // "CPU history: now 34.5 %, lowest 3.1 %, highest 80 % over 24 samples"
    QString valueText(double v) const;
    int nearestIndex(int x) const;                        // the sample drawn closest to widget x, -1 when none
    QPointF pointAt(int index) const;                     // where sample `index` is drawn

    QSize sizeHint() const override { return {200, 44}; }
    QSize minimumSizeHint() const override { return {80, 32}; }

protected:
    void paintEvent(QPaintEvent *e) override;
    bool event(QEvent *e) override;

private:
    QRectF plot() const;
    double across(int index) const;   // 0 = left, 1 = right
    void paintStretch(QPainter &p, int first, int last, const QColor &accent) const;
    QString m_name, m_unit;
    QVector<Sample> m_samples;
    double m_low = 0, m_high = 0;
    qint64 m_gap = 0;   // 0 = evenly spaced
};

} // namespace updraft::fleet_ui
