#include "updraft/catalog_ui/ProductList.h"

#include <QJsonObject>

#include <algorithm>
#include <optional>

namespace updraft::fleet_ui
{

QList<ProductList::Product> ProductList::of(const QJsonArray& machines)
{
    QMap<QString, Installs> counts; // by product
    QMap<QString, int> vendor;

    for (const QJsonValue& machine : machines)
    {
        for (const QJsonValue& value : machine.toObject().value(u"products").toArray())
        {
            const QJsonObject product = value.toObject();
            const QString name = product.value(u"product").toString();

            counts[name][product.value(u"installed").toString()]
                << Has
                {
                    machine[u"id"].toString(),
                    product.value(u"channel").toString()
                };

            vendor[name] += product.value(u"delivery").toString() == u"vendor" ? 1 : 0;
        }
    }

    QList<Product> out;

    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
    {
        Product product = summed(it.value());
        product.name = it.key();
        product.vendorMachines = vendor.value(it.key());

        out.append(product);
    }

    return out;
}

ProductList::Product ProductList::summed(const Installs& installs)
{
    Product product;
    std::optional<QtVersion> best;

    for (auto it = installs.cbegin(); it != installs.cend(); ++it)
    {
        product.versions.append({ it.key(), int(it->size()) });
        product.machines += int(it->size());

        if (const auto version = QtVersion::parse(it.key()); version && (!best || *version > *best))
        {
            best = version;
            product.newest = it.key();
        }
    }

    std::ranges::stable_sort(product.versions, isNewer);

    if (best)
    {
        product.late = lateOn(installs, product.newest, *best);
    }

    product.behind = int(product.late.size());
    return product;
}

bool ProductList::isNewer(const Version& a, const Version& b)
{
    const auto first = QtVersion::parse(a.version);
    const auto second = QtVersion::parse(b.version);

    if (first && second)
    {
        return *first > *second;
    }

    return bool(first) > bool(second);
}

QStringList ProductList::lateOn(const Installs& installs, const QString& newest, const QtVersion& best)
{
    QSet<QString> channels; // that have the newest: a machine on another one is not behind, it gets other versions

    for (const Has& has : installs.value(newest))
    {
        channels << has.channel;
    }

    QStringList late;

    for (auto it = installs.cbegin(); it != installs.cend(); ++it)
    {
        const auto version = QtVersion::parse(it.key());
        if (!version || !(best > *version))
        {
            continue; // not installed, or nobody can say
        }

        late << machinesIn(channels, *it);
    }

    return late;
}

QStringList ProductList::machinesIn(const QSet<QString>& channels, const QList<Has>& all)
{
    QStringList machines;

    for (const Has& has : all)
    {
        if (channels.contains(has.channel))
        {
            machines << has.machine;
        }
    }

    return machines;
}

} // namespace updraft::fleet_ui
