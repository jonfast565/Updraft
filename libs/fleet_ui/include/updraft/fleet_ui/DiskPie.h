#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QWidget>

namespace updraft::fleet_ui {

// A pie of used against free space on one volume. The accessible description says the figures in words.
class UPDRAFT_FLEET_UI_EXPORT DiskPie : public QWidget {
    Q_OBJECT
public:
    explicit DiskPie(QWidget *parent = nullptr);
    void setUsage(double usedGb, double totalGb);   // total <= 0 = unknown
    void clear() { setUsage(-1, -1); }
    bool known() const { return m_total > 0 && m_used >= 0 && m_used <= m_total; }
    double usedFraction() const { return known() ? m_used / m_total : 0; }
    QString summary() const;   // "Disk: 120.5 GB used of 250 GB (48%), 129.5 GB free"

    QSize sizeHint() const override { return {84, 84}; }
    QSize minimumSizeHint() const override { return {56, 56}; }

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    static QString gb(double v);
    double m_used = -1, m_total = -1;
};

} // namespace updraft::fleet_ui
