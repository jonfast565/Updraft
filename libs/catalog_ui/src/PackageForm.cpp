#include "updraft/catalog_ui/PackageForm.h"

#include "updraft/catalog_ui/ProductList.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/RuleForm.h"
#include "updraft/packager/AppPicture.h"
#include "updraft/qt_convert/QtText.h"

#include <QFileDialog>
#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;

namespace
{

constexpr const char* kTexts[] = { "name", "summary", "publisher", "homepage", "description" };
constexpr const char* kFlags[] = { "listed", "approval", "removable" };

}

QString PackageForm::q(const std::string& s)
{
    return QString::fromStdString(s);
}

Json PackageForm::list(const QStringList& all)
{
    Json out = Json::Array{};

    for (const QString& s : all)
    {
        out.push(s.toStdString());
    }

    return out;
}

PackageForm::PackageForm(ConsoleCore* core, CatalogStore* store, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_store(store),
      m_pick(
          []
          {
              return QFileDialog::getOpenFileName(nullptr, tr("Picture, or a program to take it from"), {},
                                                  tr("Pictures and programs (*.png *.icns *.ico *.exe *.app)"));
          }),
      m_audience(
          [](const QString& w)
          {
              return Catalog::validWord(w.toStdString()) ? QString() : tr("Not a group or a category value.");
          }),
      m_platforms(
          [](const QString& w)
          {
              std::string why;

              Catalog::parse(
                  Json()
                      .set("format", 1)
                      .set("serial", 1)
                      .set("issued", "2026-01-01T00:00:00Z")
                      .set("packages",
                           Json::Array{ Json().set("id", "x").set("name", "x").set("platforms", list({ w })) })
                      .dump(),
                  &why);
              return why.find("platforms") == std::string::npos ? QString()
                                                                : tr("Not a platform, such as windows-x64.");
          })
{
    connect(&m_audience, &PickModel::changed, this, &PackageForm::touched);
    connect(&m_platforms, &PickModel::changed, this, &PackageForm::touched);
    connect(store, &CatalogStore::changed, this, &PackageForm::changed);
    connect(store->pictures(), &quick_style::PictureShelf::came, this, &PackageForm::changed);
}

void PackageForm::begin(const QString& id, bool existing)
{
    const auto* there = m_store->catalog().find(id.toStdString());

    m_existing = existing && there;
    m_page = About;
    m_icon.reset();
    m_noPicture = false;
    m_pictureProblem.clear();
    m_grantBefore.clear();
    offer();

    Catalog::Package fresh;
    fresh.id = id.toStdString();
    fresh.name = fresh.id;

    fill(m_existing ? *there : fresh);
    m_before = m_existing ? fields() : Json();
    m_refused.clear();
    ++m_turn;
    emit changed();
    emit asked();
}

// What the machines have, and what the policy names, is likely what is offered next.
void PackageForm::offer()
{
    m_ids.clear();

    const auto& machines = m_core->client()->machines();

    for (const auto& p : ProductList::of(machines))
    {
        if (!m_store->catalog().find(p.name.toStdString()))
        {
            m_ids << p.name;
        }
    }

    QStringList audience = PushPlanner::groups(machines);
    QStringList platforms;

    for (const auto& c : m_core->sorting()->categories().all())
    {
        for (const auto& v : c.values)
        {
            audience << q(c.tag(v));
        }
    }

    for (const QJsonValue& m : machines)
    {
        platforms << m.toObject().value(u"platform").toString();
    }

    platforms.removeAll(QString());
    platforms.removeDuplicates();
    platforms.sort();
    m_audience.offer(audience);
    m_platforms.offer(platforms);

    auto config = [this, self = QPointer(this)](const QJsonArray& all)
    {
        if (!self)
        {
            return;
        }

        m_known = PushPlanner::factKeys(all, QStringLiteral("package."),
                                        { QStringLiteral(".version"), QStringLiteral(".state") });
        emit changed();
    };

    m_core->calls()->loadFacts(std::move(config));
}

void PackageForm::fill(const Catalog::Package& p)
{
    m_values = valuesOf(p);
    m_iconWas = q(p.icon);
    m_audience.choose(QtText::fromStd(p.audience));
    m_platforms.choose(QtText::fromStd(p.platforms));
    m_kind = Release;
    m_origin = Uploaded;

    if (const auto grant = Grant::parse(p.grant, nullptr))
    {
        fillGrant(*grant);
    }
}

QVariantMap PackageForm::valuesOf(const Catalog::Package& p)
{
    return
    {
        { "id", q(p.id) },
        { "name", q(p.name) },
        { "summary", q(p.summary) },
        { "publisher", q(p.publisher) },
        { "homepage", q(p.homepage) },
        { "description", q(p.description) },
        { "category", q(p.category) },
        { "tags", QtText::fromStd(p.tags).join(QStringLiteral(", ")) },
        { "listed", p.listed },
        { "approval", p.approval },
        { "removable", p.removable },
        { "vendor", false }
    };
}

void PackageForm::fillGrant(const Grant& g)
{
    m_kind = g.kind == Grant::Kind::System ? System : Release;
    m_values.insert(QStringLiteral("repo"), q(g.repo));
    m_origin = g.repo.empty() ? Uploaded : Followed;
    m_values.insert(QStringLiteral("vendor"), g.vendor.has_value());

    if (g.vendor)
    {
        m_values.insert(QStringLiteral("hosts"), QtText::fromStd(g.vendor->hosts).join(u'\n'));
        m_values.insert(QStringLiteral("licenses"), QtText::fromStd(g.vendor->licenses).join(u'\n'));
    }

    for (const auto& [manager, name] : g.names)
    {
        m_values.insert(q(manager), q(name));
    }

    if (g.kind != Grant::Kind::Withdrawn)
    {
        m_grantBefore = grant().dump(); // a withdrawn one is given anew
    }
}

QStringList PackageForm::words(const QString& text, QChar between)
{
    QStringList out;

    for (const QString& w : text.split(between))
    {
        if (const QString trimmed = w.trimmed(); !trimmed.isEmpty())
        {
            out << trimmed;
        }
    }

    return out;
}

void PackageForm::touched()
{
    m_refused.clear();
    emit changed();
}

void PackageForm::set(const QString& field, const QVariant& value)
{
    if (field == u"id" && m_existing)
    {
        return;
    }

    if (field == u"id" && (text("name").isEmpty() || text("name") == text("id")))
    {
        m_values.insert(QStringLiteral("name"), value);
    }

    m_values.insert(field, value);
    touched();
}

QStringList PackageForm::categories() const
{
    QStringList out{ tr("None") };

    for (const auto& c : m_store->catalog().categories)
    {
        const auto* parent = c.parent.empty() ? nullptr : m_store->catalog().category(c.parent);

        out << (parent ? q(parent->name) + QStringLiteral(": ") : QString()) + q(c.name);
    }

    return out;
}

int PackageForm::category() const
{
    const auto& all = m_store->catalog().categories;

    auto hasId = [id = text("category").toStdString()](const auto& c)
    {
        return c.id == id;
    };

    const auto it = std::ranges::find_if(all, std::move(hasId));

    return it == all.end() ? 0 : int(it - all.begin()) + 1;
}

void PackageForm::setCategory(int at)
{
    const auto& all = m_store->catalog().categories;

    set(QStringLiteral("category"), at > 0 && at <= int(all.size()) ? q(all[std::size_t(at) - 1].id) : QString());
}

int PackageForm::place() const
{
    using Kind = publish::Destination::Kind;

    return m_store->kind() == Kind::Server ? Server : m_store->kind() == Kind::GitHub ? GitHub : Folder;
}

QStringList PackageForm::repositories() const
{
    QStringList out;

    for (const auto& package : m_store->catalog().packages)
    {
        if (const auto grant = Grant::parse(package.grant, nullptr); grant && !grant->repo.empty())
        {
            out << q(grant->repo);
        }
    }

    out.removeDuplicates();
    out.sort();
    return out;
}

QStringList PackageForm::managers() const
{
    return QtText::fromStd(Grant::managers());
}

Json PackageForm::fields() const
{
    Json object = Json::Object{};

    const auto put = [&](const char* name, const QString& s)
    {
        object.set(name, s.isEmpty() ? Json() : Json(s.toStdString()));
    };

    for (const char* name : kTexts)
    {
        put(name, text(name));
    }

    if (text("name").isEmpty() && !text("id").isEmpty())
    {
        object.set("name", text("id").toStdString());
    }

    put("category", text("category"));

    for (const char* name : kFlags)
    {
        object.set(name, m_values.value(QLatin1String(name)).toBool());
    }

    for (const auto& [name, all] :
         {
             std::pair{ "tags", words(text("tags"), u',') },
             std::pair{ "audience", m_audience.chosen() },
             std::pair{ "platforms", m_platforms.chosen() }
         })
    {
        object.set(name, all.isEmpty() ? Json() : list(all));
    }

    if (m_noPicture)
    {
        object.set("icon", Json()).set("icon_plain", Json());
    }

    return object;
}

Json PackageForm::different() const
{
    Json out = Json::Object{};

    const Json now = fields();
    for (const auto& [name, value] : now.object())
    {
        if ((!m_existing && !value.isNull()) ||
            (m_existing && (!m_before.contains(name) || m_before[name].dump() != value.dump())))
        {
            out.set(name, value);
        }
    }

    return out;
}

void PackageForm::fillNames(Grant* grant) const
{
    for (const std::string& manager : Grant::managers())
    {
        if (const QString name = text(manager.c_str()); !name.isEmpty())
        {
            grant->names[manager] = name.toStdString();
        }
    }
}

Grant PackageForm::grant() const
{
    Grant grant;
    grant.package = text("id").toStdString();
    grant.number = 1; // the store gives it its own
    grant.issued = base::TimePoint{};

    if (m_kind == System)
    {
        grant.kind = Grant::Kind::System;
        fillNames(&grant);
        return grant;
    }

    grant.kind = Grant::Kind::Release;

    // a folder may be the copy of what is on GitHub: a repository that is named there stays
    grant.repo = place() == Server && m_origin == Uploaded ? std::string() : text("repo").toStdString();

    if (m_values.value(QStringLiteral("vendor")).toBool())
    {
        grant.vendor =
            Grant::Vendor
            {
                QtText::toStd(words(text("hosts"), u'\n')),
                QtText::toStd(words(text("licenses"), u'\n'))
            };
    }

    return grant;
}

bool PackageForm::grants() const
{
    return grant().dump() != m_grantBefore;
}

// The parser reads the grant last: with only this field in it, any other complaint is about the field.
QString PackageForm::judged(const char* field) const
{
    const Json value = fields()[field];

    if (value.isNull())
    {
        return {};
    }

    std::string why;
    const Json package = Json().set("id", "x").set("name", "x").set(field, value);

    Catalog::parse(Json()
                       .set("format", 1)
                       .set("serial", 1)
                       .set("issued", "2026-01-01T00:00:00Z")
                       .set("packages", Json::Array{ package })
                       .dump(),
                   &why);

    if (why.starts_with("x: grant"))
    {
        return {};
    }

    return RuleForm::said(why.starts_with("x: ") ? why.substr(3) : why);
}

QString PackageForm::grantJudged(const QString& field) const
{
    const Grant all = grant();
    Grant one = all;
    one.package = "x";

    if (all.kind == Grant::Kind::Release)
    {
        if (field != u"repo")
        {
            one.repo.clear();
        }

        if (one.vendor && field != u"hosts")
        {
            one.vendor->hosts.clear();
        }

        if (one.vendor && field != u"licenses")
        {
            one.vendor->licenses.clear();
        }
    }
    else
    {
        const std::string name = all.systemName(field.toStdString());

        if (name.empty())
        {
            return {};
        }

        one.names =
        {
            {
                field.toStdString(),
                name
            }
        };
    }

    std::string why;

    return Grant::parse(one.dump(), &why) ? QString() : RuleForm::said(why);
}

QString PackageForm::idProblem() const
{
    const std::string id = text("id").toStdString();

    if (m_existing || id.empty())
    {
        return {};
    }

    if (!Grant::validId(id))
    {
        return tr("Letters, digits and . _ - only.");
    }

    return m_store->catalog().find(id) ? tr("It is in the catalogue already.") : QString();
}

QVariantMap PackageForm::problems() const
{
    QVariantMap out;

    const auto put = [&](const QString& field, const QString& why)
    {
        if (!why.isEmpty())
        {
            out.insert(field, why);
        }
    };

    put(QStringLiteral("id"), idProblem());

    for (const char* f : kTexts)
    {
        put(QLatin1String(f), judged(f));
    }

    for (const char* f : { "tags", "audience", "platforms" })
    {
        put(QLatin1String(f), judged(f));
    }

    if (m_kind == System)
    {
        for (const QString& m : managers())
        {
            put(m, grantJudged(m));
        }
    }
    else
    {
        for (const char* f : { "repo", "hosts", "licenses" })
        {
            put(QLatin1String(f), grantJudged(QLatin1String(f)));
        }
    }

    // the parser names the field as the file does; these say what fits instead
    static const QHash<QString, QString> better
    {
        {
            QStringLiteral("tags"),
            tr("Small letters, digits and - only, with commas between; at most %1.").arg(int(Catalog::kMaxTags))
        },
        {
            QStringLiteral("homepage"),
            tr("A web address, such as https://example.com.")
        },
        {
            QStringLiteral("repo"),
            tr("An owner and a name, such as acme/notes.")
        },
        {
            QStringLiteral("hosts"),
            tr("Names of servers in small letters, one in each line; at most %1.").arg(int(Grant::kMaxHosts))
        },
        {
            QStringLiteral("licenses"),
            tr("One in each line, none twice; at most %1.").arg(int(Grant::kMaxLicenses))
        }
    };

    for (auto it = out.begin(); it != out.end(); ++it)
    {
        if (better.contains(it.key()))
        {
            *it = better.value(it.key());
        }
    }

    return out;
}

QString PackageForm::verb() const
{
    return grants() || !m_store->byServer() ? tr("Approve…") : tr("Save");
}

QString PackageForm::whyNot() const
{
    if (const QString why = m_store->whyNot(); !why.isEmpty())
    {
        return why;
    }

    if (text("id").isEmpty())
    {
        return tr("Say which product it is.");
    }

    if (const QVariantMap wrong = problems(); !wrong.isEmpty())
    {
        const QString field = wrong.firstKey();

        const auto matches = [&](const char* f)
        {
            return field == QLatin1String(f);
        };

        const bool about =
            field == u"id" || field == u"tags" || std::any_of(std::begin(kTexts), std::end(kTexts), matches);
        const bool who = field == u"audience" || field == u"platforms";

        return (about ? m_page == About
                : who ? m_page == Who
                      : m_page == Source)
                   ? tr("Something above is not right.")
               : about ? tr("Look at “About”.")
               : who   ? tr("Look at “Who gets it”.")
                       : tr("Look at “May run”.");
    }

    if (m_kind == System && grant().names.empty())
    {
        return tr("Name it for one package manager.");
    }

    if (m_kind == Release && named() && text("repo").isEmpty())
    {
        return tr("Name the GitHub repository.");
    }

    return m_existing && !grants() && different().size() == 0 && !m_icon ? tr("Nothing is different yet.") : QString();
}

QImage PackageForm::picture() const
{
    return m_icon ? m_shown : m_noPicture ? QImage() : m_store->pictures()->get(m_iconWas);
}

void PackageForm::choosePicture()
{
    if (const QString path = m_pick(); !path.isEmpty())
    {
        takePicture(path);
    }
}

void PackageForm::takePicture(const QString& path)
{
    std::string why;
    const auto found = packager::AppPicture::of(path.toStdString(), &why);

    m_pictureProblem = found ? QString() : RuleForm::said(why);

    if (found)
    {
        m_icon = pictures::IconFiles::of(*found);
        m_shown = QImage::fromData(QByteArray::fromStdString(m_icon->png), "PNG"); // made here, from pixels
        m_noPicture = false;
    }

    touched();
}

void PackageForm::removePicture()
{
    m_icon.reset();
    m_pictureProblem.clear();
    m_noPicture = !m_iconWas.isEmpty();
    touched();
}

void PackageForm::save()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    CatalogStore::Edit edit;
    const std::string id = text("id").toStdString();
    const QString name = text("name").isEmpty() ? q(id) : text("name");

    if (const Json json = different(); json.size() > 0)
    {
        edit.changes.add(Json().set("do", "describe").set("package", id).set("fields", json));
    }

    if (grants())
    {
        edit.grant = grant();
    }

    edit.icon = m_icon;
    edit.pictured = id;

    const bool vendor = edit.grant && edit.grant->vendor;
    edit.question =
    {
        m_existing ? tr("Approve %1").arg(name) : tr("Offer %1").arg(name),
        !edit.grant        ? tr("Its description in the catalogue.")
        : m_kind == System ? tr("Machines may install it with their package manager.")
        : !edit.grant->repo.empty()
            ? tr("Machines may install releases of %1 from %2.").arg(q(id), text("repo"))
            : tr("Machines may install releases of %1.").arg(q(id)),
        vendor ? tr("The vendor's own installer may run on every machine that gets it.") : QString(),
        tr("Approve")
    };

    auto done = [self = QPointer(this), turn = m_turn, id = q(id)](const QString& why)
    {
        if (!self || turn != self->m_turn)
        {
            return; // closed meanwhile
        }

        self->m_refused = RuleForm::said(why.toStdString());
        emit self->changed();

        if (why.isEmpty())
        {
            emit self->finished(id);
        }
    };

    m_store->submit(std::move(edit), std::move(done));
}

} // namespace updraft::fleet_ui
