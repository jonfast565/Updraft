#include "updraft/catalog_ui/SoftwareDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/qt_convert/QtBytes.h"
#include "updraft/qt_convert/QtText.h"

namespace updraft::fleet_ui
{

using software_ui::SoftwareShelf;

SoftwareDesk::SoftwareDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_catalog(core),
      m_sorting(core, m_catalog.store()),
      m_assigned(core, m_catalog.store()),
      m_shelf(m_catalog.store()->pictures()),
      m_versions({ "version", "machines", "share", "note" })
{
    connect(core->client(), &QtFleetClient::machinesChanged, this, &SoftwareDesk::refresh);
    connect(core->client(), &QtFleetClient::connectionChanged, this, &SoftwareDesk::show);
    connect(core->session(), &SessionController::changed, this, &SoftwareDesk::changed);
    connect(&m_catalog, &CatalogDesk::changed, this, &SoftwareDesk::show); // names and pictures come from it
    connect(&m_shelf, &SoftwareShelf::currentChanged, this, &SoftwareDesk::show);

    const auto onPackageWanted = [this](const QString& id)
    {
        m_catalog.shelf()->clearFilters();
        m_catalog.shelf()->select(id);
        setView(Catalogue);
    };

    connect(&m_sorting, &SortingDesk::packageWanted, this, onPackageWanted);

    const auto onFinished = [this]
    {
        setView(Catalogue);
    };

    connect(m_catalog.form(), &PackageForm::finished, this, onFinished);

    const auto goOn = [this]
    {
        setView(Assigned);
    };

    connect(m_assigned.form(), &AssignForm::finished, this, goOn);
}

void SoftwareDesk::keepIn(QSettings* settings)
{
    m_shelf.keepIn(settings);
    m_catalog.shelf()->keepIn(settings);

    const auto same = [](SoftwareShelf* from, SoftwareShelf* to)
    {
        auto onViewChanged = [from, to]
        {
            to->setIcons(from->icons());
        };

        connect(from, &SoftwareShelf::viewChanged, to, std::move(onViewChanged));
    }; // one choice for both views

    same(&m_shelf, m_catalog.shelf());
    same(m_catalog.shelf(), &m_shelf);
}

void SoftwareDesk::setView(int view)
{
    if (view == m_view || view < Catalogue || view > Assigned)
    {
        return;
    }

    m_view = view;
    emit viewChanged();
    emit changed();
}

void SoftwareDesk::refresh()
{
    m_got = true;
    m_products = ProductList::of(m_core->client()->machines());
    show();
}

void SoftwareDesk::empty()
{
    m_got = false;
    m_products.clear();
    m_assigned.empty();
    m_shelf.select({});
    m_catalog.shelf()->select({});
    show();
}

ProductList::Product SoftwareDesk::product() const
{
    for (const auto& p : m_products)
    {
        if (p.name == chosen())
        {
            return p;
        }
    }

    return {};
}

CatalogDesk::Item SoftwareDesk::one() const
{
    const auto* item = m_shelf.item(chosen());

    return item ? *item : CatalogDesk::Item();
}

QString SoftwareDesk::lineOf(const ProductList::Product& p)
{
    const QString machines = p.machines == 1 ? tr("1 machine") : tr("%1 machines").arg(p.machines);

    if (p.behind > 0)
    {
        return tr("%1, %2 behind %3").arg(machines).arg(p.behind).arg(p.newest);
    }

    return p.newest.isEmpty() ? tr("%1, all on the same version").arg(machines)
           : p.machines == 1  ? tr("%1, on %2").arg(machines, p.newest)
                              : tr("%1, all on %2").arg(machines, p.newest);
}

// What the machines have, by the names and pictures of the catalogue; the version is the newest that one of them has.
void SoftwareDesk::show()
{
    QList<SoftwareShelf::Group> categories;

    for (const auto& c : m_catalog.store()->catalog().categories)
    {
        categories << SoftwareShelf::Group
        {
            QString::fromStdString(c.id),
            QString::fromStdString(c.name),
            QString::fromStdString(c.parent),
            {}
        };
    }

    m_shelf.groups(categories, {});

    if (!m_got)
    {
        m_shelf.waiting(problem().isEmpty() ? SoftwareShelf::Loading : SoftwareShelf::Failed);
    }
    else
    {
        showProducts();
    }

    showVersions();
    emit changed();
}

void SoftwareDesk::showProducts()
{
    QList<CatalogDesk::Item> all;

    for (const auto& p : m_products)
    {
        CatalogDesk::Item item = m_catalog.item(p.name, nullptr);
        const bool behind = p.behind > 0;
        item.installed = true;
        item.version = p.newest;
        item.line = CatalogDesk::machinesText(p);
        item.standing = behind ? SoftwareOffer::Standing::UpdateReady : SoftwareOffer::Standing::Installed;
        item.tone = behind ? ui_style::Tone::Warning : ui_style::Tone::Neutral;
        item.rank = int(item.standing);

        all << item;
    }

    m_shelf.put(all);
}

void SoftwareDesk::showVersions()
{
    QList<QVariantMap> versions;

    const auto currentProduct = product();
    for (const auto& v : currentProduct.versions)
    {
        const QString text = v.version.isEmpty() ? tr("Unknown") : v.version;
        versions << QVariantMap
        {
            {
                "key",
                text
            },
            {
                "version",
                text
            },
            {
                "machines",
                v.machines
            },
            {
                "share",
                double(v.machines) / currentProduct.machines
            },
            {
                "note",
                v.version == currentProduct.newest && !currentProduct.newest.isEmpty()
                    ? tr("newest reported")
                    : QString()
            }
        };
    }

    m_versions.put(versions);
}

QString SoftwareDesk::vendor() const
{
    const auto currentProduct = product();

    if (currentProduct.vendorMachines == 0)
    {
        return {};
    }

    return currentProduct.vendorMachines == currentProduct.machines
               ? tr("Installed by the vendor's own installer.")
               : tr("Installed by the vendor's own installer on %1.").arg(currentProduct.vendorMachines);
}

QString SoftwareDesk::sendText() const
{
    const auto currentProduct = product();

    return currentProduct.behind > 0 && !currentProduct.newest.isEmpty()
               ? tr("Send to %1 behind…").arg(currentProduct.behind)
               : tr("Send update…");
}

QString SoftwareDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

void SoftwareDesk::push()
{
    const auto currentProduct = product();
    if (!currentProduct.name.isEmpty())
    {
        m_core->openPush(fleet::CommandAction::Install, currentProduct.name,
                         currentProduct.newest.isEmpty() ? QStringList() : currentProduct.late, nullptr,
                         currentProduct.behind > 0 ? currentProduct.newest : QString());
    }
}

void SoftwareDesk::offer()
{
    if (!chosen().isEmpty() && !offered())
    {
        m_catalog.offer(chosen());
    }
}

void SoftwareDesk::close()
{
    m_shelf.select({});
    m_catalog.close();
}

QString SoftwareDesk::problem() const
{
    return m_core->client()->problem();
}

} // namespace updraft::fleet_ui
