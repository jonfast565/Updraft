#include "updraft/fleet_ui/CatalogDesk.h"

#include "updraft/qt_convert/QtText.h"

#include <QLocale>

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using software_ui::SoftwareShelf;
using ui_style::Tone;
using Standing = SoftwareOffer::Standing;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

}

CatalogDesk::CatalogDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_store(new CatalogStore(core, this)),
      m_shelf(m_store->pictures()),
      m_form(core, m_store)
{
    connect(m_store, &CatalogStore::changed, this, &CatalogDesk::refresh);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &CatalogDesk::refresh);
    connect(&m_shelf, &SoftwareShelf::currentChanged, this, &CatalogDesk::changed);
    connect(m_store->pictures(), &quick_style::PictureShelf::came, this, &CatalogDesk::changed);
    connect(&m_form, &PackageForm::finished, this,
            [this](const QString& id)
            {
                m_shelf.clearFilters(); // so that it is seen
                m_shelf.select(id);
                said(tr("Published."))({});
            });
}

QString CatalogDesk::machinesText(const ProductList::Product& p)
{
    const QString machines = p.machines == 1 ? tr("1 machine") : tr("%1 machines").arg(p.machines);
    return p.behind > 0 ? tr("%1 of %2 behind").arg(p.behind).arg(p.machines) : machines;
}

CatalogDesk::Item CatalogDesk::item(const QString& product, const ProductList::Product* on) const
{
    Item i;
    i.id = i.name = product;
    i.installed = on && on->machines > 0;
    i.version = m_store->versionOf(product.toStdString());
    const auto say = [&](Standing s, const QString& line, Tone tone)
    {
        i.standing = s;
        i.line = line;
        i.tone = tone;
        i.rank = int(s);
    };

    if (i.installed)
    {
        say(on->behind > 0 ? Standing::UpdateReady : Standing::Installed, machinesText(*on),
            on->behind > 0 ? Tone::Warning : Tone::Neutral);
    }

    const auto* p = m_store->catalog().find(product.toStdString());

    if (!p)
    {
        return i;
    }

    i.name = q(p->name);
    i.summary = q(p->summary);
    i.publisher = q(p->publisher);
    i.category = q(p->category);
    i.tags = QtText::fromStd(p->tags);
    i.icon = q(p->icon);

    std::string why;
    const auto grant = Catalog::grantOf(*p, m_core->fleetTrust()->trust(), {}, base::Time::now(), &why);
    if (!grant)
    {
        say(Standing::Unavailable, tr("Its grant doesn't count"), Tone::Danger);
    }
    else if (grant->kind == Grant::Kind::Withdrawn)
    {
        say(Standing::Withdrawn, tr("Withdrawn"), Tone::Neutral);
    }
    else if (grant->kind == Grant::Kind::Release && i.version.isEmpty())
    {
        say(Standing::Unavailable, tr("No version yet"), Tone::Warning);
    }
    else if (!i.installed)
    {
        p->approval ? say(Standing::NeedsApproval, tr("On request"), Tone::Neutral)
                    : say(Standing::Available, p->listed ? tr("Offered") : tr("Not shown"), Tone::Neutral);
    }

    return i;
}

void CatalogDesk::refresh()
{
    m_products = ProductList::of(m_core->client()->machines());
    const auto& c = m_store->catalog();
    QList<SoftwareShelf::Group> categories, collections;

    for (const auto& one : c.categories)
    {
        categories << SoftwareShelf::Group
        {
            q(one.id),
            q(one.name),
            q(one.parent),
            {}
        };
    }

    for (const auto& one : c.collections)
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

    if (const auto s = m_store->state(); s == CatalogStore::Loading || s == CatalogStore::Failed)
    {
        m_shelf.waiting(s == CatalogStore::Loading ? SoftwareShelf::Loading : SoftwareShelf::Failed);
    }
    else
    {
        QList<Item> all;

        for (const auto& p : c.packages)
        {
            const auto it = std::find_if(m_products.cbegin(), m_products.cend(),
                                         [id = q(p.id)](const auto& on)
                                         {
                                             return on.name == id;
                                         });
            all << item(q(p.id), it == m_products.cend() ? nullptr : &*it);
        }

        m_shelf.put(all);
    }

    emit changed();
}

CatalogDesk::Item CatalogDesk::one() const
{
    const Item* i = m_shelf.item(chosen());
    return i ? *i : Item();
}

QString CatalogDesk::description() const
{
    const auto* p = package();
    return p ? q(p->description) : QString();
}

QVariantList CatalogDesk::facts() const
{
    const auto* p = package();

    if (!p)
    {
        return {};
    }

    QVariantList out;
    const auto fact = [&](const QString& label, const QString& value)
    {
        if (!value.isEmpty())
        {
            out << QVariantMap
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
    };

    const auto words = [](const std::vector<std::string>& all)
    {
        return QtText::fromStd(all).join(QStringLiteral(", "));
    };

    fact(tr("Product"), q(p->id));
    fact(tr("Version"), m_store->versionOf(p->id));
    fact(tr("Category"), m_shelf.categoryName(q(p->category)));
    fact(tr("Tags"), words(p->tags));
    fact(tr("For"), p->audience.empty()
                        ? tr("Everyone")
                        : m_core->sorting()->labels(QtText::fromStd(p->audience)).join(QStringLiteral(", ")));
    fact(tr("Platforms"), words(p->platforms));
    fact(tr("People"), !p->listed ? tr("Don't see it") : p->approval ? tr("Have to ask for it") : tr("May install it"));
    fact(tr("Removing"), p->removable ? tr("Anyone at the machine") : tr("Only from here"));
    fact(tr("Website"), q(p->homepage));

    if (const auto g = Grant::parse(p->grant, nullptr); g && g->kind != Grant::Kind::Withdrawn)
    {
        fact(tr("May run"), g->kind == Grant::Kind::System ? tr("The system's package manager")
                            : g->vendor                    ? tr("The vendor's installer")
                                                           : tr("Updraft packages"));

        for (const auto& [manager, name] : g->names)
        {
            fact(q(manager), q(name));
        }

        fact(tr("Releases"), q(g->repo));

        if (g->vendor)
        {
            fact(tr("Downloads from"), words(g->vendor->hosts));
        }

        if (g->vendor)
        {
            fact(tr("Licences accepted"), words(g->vendor->licenses));
        }

        fact(tr("Allowed since"),
             QLocale().toString(
                 QDateTime::fromSecsSinceEpoch(
                     std::chrono::duration_cast<std::chrono::seconds>(g->issued.time_since_epoch()).count())
                     .date(),
                 QLocale::ShortFormat));
    }

    return out;
}

QString CatalogDesk::whyNotSend() const
{
    if (!m_core->session()->gate()->may("operator"))
    {
        return m_core->session()->gate()->why("operator");
    }

    const auto* p = package();
    const auto g = p ? Grant::parse(p->grant, nullptr) : std::nullopt;

    if (!g || g->kind == Grant::Kind::Withdrawn)
    {
        return tr("It is withdrawn.");
    }

    if (g->kind == Grant::Kind::System)
    {
        return systemName().empty() ? tr("Package managers call it different names. Assign it instead.") : QString();
    }

    return m_store->versionOf(p->id).isEmpty() ? tr("There is no version of it yet.") : QString();
}

// A packages command names a package once, for whatever manager a machine has.
std::string CatalogDesk::systemName() const
{
    const auto* p = package();
    const auto g = p ? Grant::parse(p->grant, nullptr) : std::nullopt;

    if (!g || g->kind != Grant::Kind::System || g->names.empty())
    {
        return {};
    }

    const std::string& name = g->names.begin()->second;
    return std::ranges::all_of(g->names,
                               [&](const auto& n)
                               {
                                   return n.second == name;
                               })
               ? name
               : std::string();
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

// ---- doing something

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

    CatalogStore::Edit e;
    e.grant.emplace();
    e.grant->package = package()->id;

    e.question =
    {
        tr("Withdraw %1").arg(name()), tr("Nobody can install it any more."),
        tr("Machines that have it keep it, and get no updates."), tr("Withdraw")
    };

    m_store->submit(std::move(e), said(tr("%1 is withdrawn.").arg(name())));
}

void CatalogDesk::remove()
{
    if (!package() || !m_ask)
    {
        return;
    }

    m_ask(
    {
        tr("Remove %1 from the catalogue?").arg(name()),
        tr("Its description and grant are gone. Machines that have it keep it."), tr("Remove")
    },
          [this, id = package()->id, name = name()]
          {
              CatalogStore::Edit e;
              e.changes.add(Json().set("do", "remove").set("package", id));

              e.question =
              {
                  tr("Remove %1").arg(name),
                  tr("The catalogue without it."),
                  {},
                  tr("Approve")
              };

              m_store->submit(std::move(e), said(tr("%1 is no longer in the catalogue.").arg(name)));
          });
}

// A package of the operating system goes by the name that each package manager has for it, so that one is not sent as a product.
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
