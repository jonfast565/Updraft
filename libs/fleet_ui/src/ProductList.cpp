#include "updraft/fleet_ui/ProductList.h"

#include "updraft/qt_convert/QtVersion.h"

#include <QJsonObject>
#include <QMap>
#include <QSet>

#include <algorithm>
#include <optional>

namespace updraft::fleet_ui
{

QList<ProductList::Product> ProductList::of(const QJsonArray& machines)
{
    struct Has
    {
        QString machine;
        QString channel;
    };

    QMap<QString, QMap<QString, QList<Has>>> counts; // product -> version -> machines
    QMap<QString, int> vendor;

    for (const QJsonValue& m : machines)
    {
        for (const QJsonValue& p : m.toObject().value(u"products").toArray())
        {
            const QJsonObject object = p.toObject();

            counts[object.value(u"product").toString()][object.value(u"installed").toString()]
                << Has
                {
                    m[u"id"].toString(),
                    object.value(u"channel").toString()
                };

            if (object.value(u"delivery").toString() == u"vendor")
            {
                vendor[object.value(u"product").toString()]++;
            }
        }
    }

    QList<Product> out;

    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
    {
        Product product;
        product.name = it.key();
        product.vendorMachines = vendor.value(it.key());
        std::optional<QtVersion> best;

        for (auto v = it->cbegin(); v != it->cend(); ++v)
        {
            product.versions.append({ v.key(), int(v->size()) });
            product.machines += int(v->size());

            if (const auto ver = QtVersion::parse(v.key()); ver && (!best || *ver > *best))
            {
                best = ver;
                product.newest = v.key();
            }
        }

        const auto isBefore = [](const Version& a, const Version& b)
        {
            const auto va = QtVersion::parse(a.version);
            const auto vb = QtVersion::parse(b.version);

            if (va && vb)
            {
                return *va > *vb;
            }

            return bool(va) > bool(vb);
        };

        std::ranges::stable_sort(product.versions, isBefore);
        QSet<QString> channels; // that have the newest: a machine on another one is not behind, it gets other versions

        for (const Has& h : it->value(product.newest))
        {
            if (best)
            {
                channels << h.channel;
            }
        }

        for (auto v = it->cbegin(); v != it->cend(); ++v)
        {
            const auto ver = QtVersion::parse(v.key());
            if (!ver || !best || !(*best > *ver))
            {
                continue; // not installed, or nobody can say
            }

            for (const Has& h : *v)
            {
                if (channels.contains(h.channel))
                {
                    product.late << h.machine;
                }
            }
        }

        product.behind = int(product.late.size());
        out.append(product);
    }

    return out;
}

} // namespace updraft::fleet_ui
