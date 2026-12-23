#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/VersionBar.h"

#include <QJsonArray>
#include <QVBoxLayout>
#include <QWidget>

namespace updraft::fleet_ui {

// One card per product: how many machines run which version, how many are behind the newest, and a Push button.
class UPDRAFT_FLEET_UI_EXPORT SoftwarePage : public QWidget {
    Q_OBJECT
public:
    struct Product { QString name; QList<VersionBar::Segment> versions; QString newest; int machines = 0, behind = 0; int vendorMachines = 0; };   // vendorMachines: installed by the vendor's own installer
    explicit SoftwarePage(QWidget *parent = nullptr);
    void setMachines(const QJsonArray &machines);
    static QList<Product> summarize(const QJsonArray &machines);   // by product name; versions newest first
    int cards() const { return m_cards; }

signals:
    void pushRequested(const QString &product, const QString &version);   // version: the newest reported, "" when none is behind

private:
    QVBoxLayout *m_body;
    int m_cards = 0;
};

} // namespace updraft::fleet_ui
