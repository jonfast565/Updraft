#include "updraft/fleet_ui/ProductList.h"
#include "updraft/qt_convert/QtVersion.h"

#include <QJsonObject>
#include <QMap>

#include <algorithm>
#include <optional>

namespace updraft::fleet_ui {

QList<ProductList::Product> ProductList::of(const QJsonArray &machines)
{
    QMap<QString, QMap<QString, int>> counts;   // product -> version -> machines
    QMap<QString, int> vendor;
    for (const QJsonValue &m : machines)
        for (const QJsonValue &p : m.toObject().value(u"products").toArray()) {
            const QJsonObject o = p.toObject();
            counts[o.value(u"product").toString()][o.value(u"installed").toString()]++;
            if (o.value(u"delivery").toString() == u"vendor") vendor[o.value(u"product").toString()]++;
        }
    QList<Product> out;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        Product p;
        p.name = it.key();
        p.vendorMachines = vendor.value(it.key());
        std::optional<QtVersion> best;
        for (auto v = it->cbegin(); v != it->cend(); ++v) {
            p.versions.append({v.key(), v.value()});
            p.machines += v.value();
            if (const auto ver = QtVersion::parse(v.key()); ver && (!best || *ver > *best)) { best = ver; p.newest = v.key(); }
        }
        std::stable_sort(p.versions.begin(), p.versions.end(), [](const Version &a, const Version &b) {
            const auto va = QtVersion::parse(a.version), vb = QtVersion::parse(b.version);
            if (va && vb) return *va > *vb;
            return bool(va) > bool(vb);
        });
        for (const auto &s : p.versions) if (s.version != p.newest) p.behind += s.machines;
        out.append(p);
    }
    return out;
}

} // namespace updraft::fleet_ui
