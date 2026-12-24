#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ProductList.h"
#include <QList>
#include <QRectF>
#include <QWidget>

namespace updraft::fleet_ui {

// How many machines run each version of one product, as one stacked bar with a legend. The newest version is the accent
// colour and the rest are grays (emphasis, not a rainbow); segments are separated by a 2px gap of the surface.
class UPDRAFT_FLEET_UI_EXPORT VersionBar : public QWidget {
    Q_OBJECT
public:
    using Segment = ProductList::Version;
    explicit VersionBar(QWidget *parent = nullptr);
    void setSegments(QList<Segment> segments);            // any order; the bar sorts newest first
    QList<Segment> segments() const { return m_segments; }
    QString summary() const;                               // also the accessible description

    // Geometry shared with the tests: one rect per count along `bar`, `gap` apart, never narrower than 3px.
    static QList<QRectF> layout(const QList<int> &counts, const QRectF &bar, qreal gap = 2);

    QSize sizeHint() const override { return {320, 44}; }
    QSize minimumSizeHint() const override { return {120, 44}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QColor colorFor(int index) const;
    QList<Segment> m_segments;
};

} // namespace updraft::fleet_ui
