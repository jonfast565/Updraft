// +--------------------------------------------------------------------------------------------------+
// | File:        ProductList.h                                                                       |
// | Description: What machines report as installed, a product at a time.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/Export.h"
#include "updraft/qt_convert/QtVersion.h"

#include <QJsonArray>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

namespace updraft::fleet_ui
{

// What machines report as installed, a product at a time.
class UPDRAFT_CATALOG_UI_EXPORT ProductList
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

private:
    struct Has
    {
        QString machine;
        QString channel;
    };

    using Installs = QMap<QString, QList<Has>>; // one product's machines by version

    static Product summed(const Installs& installs);
    static bool isNewer(const Version& a, const Version& b);
    static QStringList lateOn(const Installs& installs, const QString& newest, const QtVersion& best);
    static QStringList machinesIn(const QSet<QString>& channels, const QList<Has>& all);
};

} // namespace updraft::fleet_ui
