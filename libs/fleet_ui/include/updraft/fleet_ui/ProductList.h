#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QJsonArray>
#include <QList>
#include <QString>

namespace updraft::fleet_ui {

// What machines report as installed, a product at a time.
class UPDRAFT_FLEET_UI_EXPORT ProductList {
public:
    struct Version { QString version; int machines = 0; };
    struct Product { QString name; QList<Version> versions; QString newest; int machines = 0, behind = 0; int vendorMachines = 0; };   // vendorMachines: installed by the vendor's own installer
    static QList<Product> of(const QJsonArray &machines);   // by product name; versions newest first
};

} // namespace updraft::fleet_ui
