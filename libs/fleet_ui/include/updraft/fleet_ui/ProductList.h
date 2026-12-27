// +--------------------------------------------------------------------------------------------------+
// | File:        ProductList.h                                                                       |
// | Description: What machines report as installed, a product at a time.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace updraft::fleet_ui
{

// What machines report as installed, a product at a time.
class UPDRAFT_FLEET_UI_EXPORT ProductList
{
public:
    struct Version
    {
        QString version;
        int machines = 0;
    };

    struct Product
    {
        QString name;
        QList<Version> versions;
        QString newest;
        int machines = 0;
        int behind = 0;
        int vendorMachines = 0;
        QStringList late;
    }; // vendorMachines: installed by the vendor's own installer; late: which machines are behind

    static QList<Product> of(const QJsonArray& machines); // by product name; versions newest first
};

} // namespace updraft::fleet_ui
