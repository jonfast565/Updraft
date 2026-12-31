#include "updraft/catalog_ui/CatalogDesk.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/rule_lang/Packages.h"

#include <QLocale>

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using software_ui::SoftwareShelf;
using ui_style::Tone;
using Standing = SoftwareOffer::Standing;

QString CatalogDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

CatalogDesk::CatalogDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_store(new CatalogStore(core, this)),
      m_library(core, m_store),
      m_shelf(m_store->pictures()),
      m_form(core, m_store)
{
    connect(m_store, &CatalogStore::changed, this, &CatalogDesk::refresh);
    connect(&m_library, &ReleaseLibrary::changed, this, &CatalogDesk::refresh);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &CatalogDesk::refresh);
    connect(&m_shelf, &SoftwareShelf::currentChanged, this, &CatalogDesk::changed);
    connect(m_store->pictures(), &quick_style::PictureShelf::came, this, &CatalogDesk::changed);

    const auto onFinished = [this](const QString& id)
    {
        m_shelf.clearFilters(); // so that it is seen
        m_shelf.select(id);
        said(tr("Published."))({});
    };

    connect(&m_form, &PackageForm::finished, this, onFinished);
}

QString CatalogDesk::machinesText(const ProductList::Product& p)
{
    const QString machines = p.machines == 1 ? tr("1 machine") : tr("%1 machines").arg(p.machines);

    return p.behind > 0 ? tr("%1 of %2 behind").arg(p.behind).arg(p.machines) : machines;
}

CatalogDesk::Item CatalogDesk::item(const QString& product, const ProductList::Product* on) const
{
    Item item;
    item.id = item.name = product;
    item.installed = on && on->machines > 0;
    item.version = m_store->versionOf(product.toStdString());

    const auto say = [&](Standing s, const QString& line, Tone tone)
    {
        item.standing = s;
        item.line = line;
        item.tone = tone;
        item.rank = int(s);
    };

    if (item.installed)
    {
        say(on->behind > 0 ? Standing::UpdateReady : Standing::Installed, machinesText(*on),
            on->behind > 0 ? Tone::Warning : Tone::Neutral);
    }

    const auto* found = m_store->catalog().find(product.toStdString());

    if (!found)
    {
        return item;
    }

    item.name = q(found->name);
    item.summary = q(found->summary);
    item.publisher = q(found->publisher);
    item.category = q(found->category);
    item.tags = QtText::fromStd(found->tags);
    item.icon = q(found->icon);

    std::string why;
    const auto grant = Catalog::grantOf(*found, m_core->fleetTrust()->trust(), {}, base::Time::now(), &why);
    if (!grant)
    {
        say(Standing::Unavailable, tr("Its grant doesn't count"), Tone::Danger);
    }
    else if (grant->kind == Grant::Kind::Withdrawn)
    {
        say(Standing::Withdrawn, tr("Withdrawn"), Tone::Neutral);
    }
    else if (grant->kind == Grant::Kind::Release && item.version.isEmpty())
    {
        say(Standing::Unavailable,
            m_library.versions(product).isEmpty() ? tr("No version yet") : tr("Not rolled out yet"), Tone::Warning);
    }
    else if (!item.installed)
    {
        found->approval ? say(Standing::NeedsApproval, tr("On request"), Tone::Neutral)
                        : say(Standing::Available, found->listed ? tr("Offered") : tr("Not shown"), Tone::Neutral);
    }

    return item;
}

void CatalogDesk::refresh()
{
    m_products = ProductList::of(m_core->client()->machines());

    const auto& catalog = m_store->catalog();
    QList<SoftwareShelf::Group> categories;
    QList<SoftwareShelf::Group> collections;

    for (const auto& one : catalog.categories)
    {
        categories << SoftwareShelf::Group
        {
            q(one.id),
            q(one.name),
            q(one.parent),
            {}
        };
    }

    for (const auto& one : catalog.collections)
    {
        collections << SoftwareShelf::Group
        {
            q(one.id),
            q(one.name),
            {},
            QtText::fromStd(one.packages)
        };
    }

    m_shelf.groups(categories, collections);

    if (const auto state = m_store->state(); state == CatalogStore::Loading || state == CatalogStore::Failed)
    {
        m_shelf.waiting(state == CatalogStore::Loading ? SoftwareShelf::Loading : SoftwareShelf::Failed);
    }
    else
    {
        QList<Item> all;

        for (const auto& p : catalog.packages)
        {
            auto hasName = [id = q(p.id)](const auto& on)
            {
                return on.name == id;
            };

            const auto it = std::find_if(m_products.cbegin(), m_products.cend(), std::move(hasName));

            all << item(q(p.id), it == m_products.cend() ? nullptr : &*it);
        }

        m_shelf.put(all);
    }

    emit changed();
}

CatalogDesk::Item CatalogDesk::one() const
{
    const Item* item = m_shelf.item(chosen());

    return item ? *item : Item();
}

QString CatalogDesk::description() const
{
    const auto* currentPackage = package();

    return currentPackage ? q(currentPackage->description) : QString();
}

QVariantList CatalogDesk::facts() const
{
    const auto* currentPackage = package();

    if (!currentPackage)
    {
        return {};
    }

    QVariantList out;

    const auto fact = [&](const QString& label, const QString& value)
    {
        addFact(&out, label, value);
    };

    fact(tr("Product"), q(currentPackage->id));
    fact(tr("Version"), m_store->versionOf(currentPackage->id));
    fact(tr("Category"), m_shelf.categoryName(q(currentPackage->category)));
    fact(tr("Tags"), joined(currentPackage->tags));
    fact(tr("For"),
         currentPackage->audience.empty()
             ? tr("Everyone")
             : m_core->sorting()->labels(QtText::fromStd(currentPackage->audience)).join(QStringLiteral(", ")));
    fact(tr("Platforms"), joined(currentPackage->platforms));
    fact(tr("People"), !currentPackage->listed    ? tr("Don't see it")
                       : currentPackage->approval ? tr("Have to ask for it")
                                                  : tr("May install it"));
    fact(tr("Removing"), currentPackage->removable ? tr("Anyone at the machine") : tr("Only from here"));
    fact(tr("Website"), q(currentPackage->homepage));

    if (const auto grant = Grant::parse(currentPackage->grant, nullptr); grant && grant->kind != Grant::Kind::Withdrawn)
    {
        out += grantFacts(*grant);
    }

    return out;
}

void CatalogDesk::addFact(QVariantList* out, const QString& label, const QString& value)
{
    if (value.isEmpty())
    {
        return;
    }

    *out << QVariantMap
    {
        {
            "label",
            label
        },
        {
            "value",
            value
        }
    };
}

QString CatalogDesk::originOf(const Grant& grant) const
{
    if (!grant.repo.empty())
    {
        return tr("%1 on GitHub").arg(q(grant.repo));
    }

    return m_store->byServer() && grant.kind == Grant::Kind::Release ? tr("Uploaded") : QString();
}

QVariantList CatalogDesk::grantFacts(const Grant& grant) const
{
    QVariantList out;

    const auto fact = [&](const QString& label, const QString& value)
    {
        addFact(&out, label, value);
    };

    fact(tr("May run"), grant.kind == Grant::Kind::System ? tr("The system's package manager")
                        : grant.vendor                    ? tr("The vendor's installer")
                                                          : tr("Updraft packages"));

    for (const auto& [manager, name] : grant.names)
    {
        fact(q(manager), q(name));
    }

    fact(tr("Releases"), originOf(grant));
    fact(tr("In the library"), m_library.versions(q(grant.package)).mid(0, kShownVersions).join(QStringLiteral(", ")));

    if (grant.vendor)
    {
        fact(tr("Downloads from"), joined(grant.vendor->hosts));
    }

    if (grant.vendor)
    {
        fact(tr("Licences accepted"), joined(grant.vendor->licenses));
    }

    fact(tr("Allowed since"),
         QLocale().toString(
             QDateTime::fromSecsSinceEpoch(
                 std::chrono::duration_cast<std::chrono::seconds>(grant.issued.time_since_epoch()).count())
                 .date(),
             QLocale::ShortFormat));

    return out;
}

QString CatalogDesk::joined(const std::vector<std::string>& all)
{
    return QtText::fromStd(all).join(QStringLiteral(", "));
}

QString CatalogDesk::whyNotSend() const
{
    if (!m_core->session()->gate()->may("operator"))
    {
        return m_core->session()->gate()->why("operator");
    }

    const auto* currentPackage = package();
    const auto grant = currentPackage ? Grant::parse(currentPackage->grant, nullptr) : std::nullopt;

    if (!grant || grant->kind == Grant::Kind::Withdrawn)
    {
        return tr("It is withdrawn.");
    }

    if (grant->kind == Grant::Kind::System)
    {
        return systemName().empty() ? tr("Package managers call it different names. Assign it instead.") : QString();
    }

    return !m_store->versionOf(currentPackage->id).isEmpty() ? QString()
           : m_library.versions(chosen()).isEmpty()          ? tr("There is no version of it yet.")
                                                             : tr("No version of it is rolled out yet.");
}

// A packages command names a package once, for whatever manager a machine has.
std::string CatalogDesk::systemName() const
{
    const auto* currentPackage = package();
    const auto grant = currentPackage ? Grant::parse(currentPackage->grant, nullptr) : std::nullopt;

    if (!grant || grant->kind != Grant::Kind::System || grant->names.empty())
    {
        return {};
    }

    const std::string& name = grant->names.begin()->second;

    const auto matches = [&](const auto& n)
    {
        return n.second == name;
    };

    return std::ranges::all_of(grant->names, matches) ? name : std::string();
}

QString CatalogDesk::emptyTitle() const
{
    return m_store->state() == CatalogStore::Nowhere ? tr("Nowhere to publish") : tr("Nothing is offered yet");
}

QString CatalogDesk::emptyText() const
{
    return m_store->state() == CatalogStore::Nowhere ? tr("Choose where approved files go in Settings, Publishing.")
                                                     : tr("People can install what you offer here.");
}

QString CatalogDesk::emptyAction() const
{
    return m_store->state() == CatalogStore::Nowhere ? tr("Open Publishing")
           : whyNot().isEmpty()                      ? tr("Offer…")
                                                     : QString();
}

void CatalogDesk::startEmpty()
{
    if (m_store->state() == CatalogStore::Nowhere)
    {
        emit publishingWanted();
    }
    else
    {
        offer();
    }
}

CatalogStore::Done CatalogDesk::said(const QString& done)
{
    return [core = m_core, done](const QString& why)
    {
        core->showNotice(why.isEmpty() ? done : why, why.isEmpty() ? Tone::Success : Tone::Danger);
    };
}

void CatalogDesk::offer(const QString& product)
{
    m_form.begin(product, false);
}

void CatalogDesk::withdraw()
{
    if (!package())
    {
        return;
    }

    CatalogStore::Edit edit;

    edit.grant.emplace();
    edit.grant->package = package()->id;

    edit.question =
    {
        tr("Withdraw %1").arg(name()), tr("Nobody can install it any more."),
        tr("Machines that have it keep it, and get no updates."), tr("Withdraw")
    };

    m_store->submit(std::move(edit), said(tr("%1 is withdrawn.").arg(name())));
}

void CatalogDesk::remove()
{
    if (!package() || !m_ask)
    {
        return;
    }

    const auto removePackage = [this, id = package()->id, name = name()]
    {
        CatalogStore::Edit edit;

        edit.changes.add(Json().set("do", "remove").set("package", id));

        edit.question =
        {
            tr("Remove %1").arg(name),
            tr("The catalogue without it."),
            {},
            tr("Approve")
        };

        m_store->submit(std::move(edit), said(tr("%1 is no longer in the catalogue.").arg(name)));
    };

    m_ask(
    {
        tr("Remove %1 from the catalogue?").arg(name()),
        tr("Its description and grant are gone. Machines that have it keep it."), tr("Remove")
    },
          removePackage);
}

// A package of the operating system goes by the name that each package manager has for it, so that one is not sent as a
// product.
void CatalogDesk::send()
{
    if (!whyNotSend().isEmpty())
    {
        return;
    }

    const fleet::Packages named
    {
        fleet::Packages::Op::Install,
        { { systemName(), {} } }
    };

    if (!systemName().empty())
    {
        return m_core->openPush(fleet::CommandAction::Packages, {}, {}, &named);
    }

    m_core->openPush(fleet::CommandAction::Install, chosen(), {}, nullptr, m_store->versionOf(chosen().toStdString()));
}

void CatalogDesk::approveAgain()
{
    m_store->approveAgain(said(tr("Approved again.")));
}

} // namespace updraft::fleet_ui
