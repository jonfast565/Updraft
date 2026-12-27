#include "updraft/publish/CatalogEditor.h"

#include <algorithm>

namespace updraft::publish
{

using base::Json;

namespace
{

template <class List>
auto place(List& all, const std::string& id)
{
    return std::find_if(all.begin(), all.end(),
                        [&](const auto& one)
                        {
                            return one.id == id;
                        });
}

template <class List, class One>
void put(List& all, One one)
{
    const auto it = place(all, one.id);
    if (it == all.end())
    {
        all.push_back(std::move(one));
    }
    else
    {
        *it = std::move(one);
    }
}

// Numbers go by the clock. One far ahead of it was made up by somebody, and nothing could follow it, so it does not count. Who signed it is
// not asked: a withdrawal stays one when its signer has gone.
bool couldBe(std::int64_t number, base::TimePoint now)
{
    constexpr std::chrono::hours kAhead{ 24 };
    return number <= std::chrono::duration_cast<std::chrono::seconds>((now + kAhead).time_since_epoch()).count();
}

base::TimePoint seconds(base::TimePoint t)
{
    return std::chrono::floor<std::chrono::seconds>(t);
}

} // namespace

base::Result<CatalogEditor> CatalogEditor::parse(std::string_view json)
{
    CatalogEditor e;

    if (json.empty())
    { // a new one starts sorted; the names can be changed, and what nobody wants removed
        e.m_catalog.categories =
        {
            {
                "productivity",
                "Productivity",
                ""
            },
            {
                "communication",
                "Communication",
                ""
            },
            {
                "browsers",
                "Browsers",
                ""
            },
            {
                "development",
                "Development",
                ""
            },
            {
                "design",
                "Design & media",
                ""
            },
            {
                "security",
                "Security",
                ""
            },
            {
                "utilities",
                "Utilities",
                ""
            },
            {
                "drivers",
                "Drivers & system",
                ""
            }
        };

        return e;
    }

    std::string why;
    auto c = Catalog::parse(json, &why);

    if (!c)
    {
        return base::Error
        {
            base::Error::Kind::Parse,
            "the catalogue is not valid: " + why
        };
    }

    e.m_catalog = std::move(*c);
    return e;
}

// Checked as it would be read, with a serial a new one does not have yet.
std::string CatalogEditor::take(Catalog next)
{
    Catalog tried = next;

    if (tried.serial == 0)
    {
        tried.serial = 1;
    }

    std::string why = tried.problem();

    if (why.empty())
    {
        m_catalog = std::move(next);
    }

    return why;
}

std::string CatalogEditor::grant(const std::string& text, const std::string& signatures, const Trust& trust,
                                 base::TimePoint now)
{
    std::string why;
    const auto g = Grant::parse(text, &why);

    if (!g)
    {
        return "the grant is not valid: " + why;
    }

    Catalog::Package p;
    p.id = p.name = g->package;

    if (const auto* there = m_catalog.find(p.id))
    {
        p = *there;
    }

    const auto before = p.grant.empty() ? std::nullopt : Grant::parse(p.grant, nullptr);
    if (before && couldBe(before->number, now) && g->number <= before->number)
    {
        return "the grant for " + p.id + " is not newer than the one that is there";
    }

    p.grant = text;
    p.grantSignatures = signatures;

    if (!Catalog::grantOf(p, trust, {}, now, &why))
    {
        return "the grant for " + p.id + " does not count: " + why;
    }

    Catalog next = m_catalog;
    put(next.packages, std::move(p));
    return take(std::move(next));
}

std::string CatalogEditor::describe(const std::string& package, const Json& fields)
{
    const auto it = place(m_catalog.packages, package);

    if (it == m_catalog.packages.end())
    {
        return "there is no package " + package;
    }

    if (!fields.isObject() || fields.size() == 0)
    {
        return "nothing to change";
    }

    if (fields.contains("id") || fields.contains("grant"))
    {
        return "a package's id and grant are not text to change";
    }

    Json all = *Json::parse(m_catalog.dump());
    Json::Array packages = all["packages"].array();
    Json& one = packages[std::size_t(it - m_catalog.packages.begin())];

    if (fields.contains("icon") && !fields.contains("icon_plain"))
    {
        one.erase("icon_plain"); // it shows the old picture
    }

    for (const auto& [name, value] : fields.object())
    {
        if (value.isNull())
        {
            one.erase(name);
        }
        else
        {
            one.set(name, value);
        }
    }

    if (m_catalog.serial == 0)
    {
        all.set("serial", 1);
    }

    std::string why;
    auto next = Catalog::parse(all.set("packages", std::move(packages)).dump(), &why);

    if (!next)
    {
        return why;
    }

    next->serial = m_catalog.serial;
    m_catalog = std::move(*next);
    return {};
}

std::string CatalogEditor::remove(const std::string& package)
{
    if (!m_catalog.find(package))
    {
        return "there is no package " + package;
    }

    Catalog next = m_catalog;
    std::erase_if(next.packages,
                  [&](const Catalog::Package& p)
                  {
                      return p.id == package;
                  });

    for (Catalog::Collection& c : next.collections)
    {
        std::erase(c.packages, package);
    }

    return take(std::move(next));
}

std::string CatalogEditor::setCategory(const Catalog::Category& c)
{
    Catalog next = m_catalog;
    put(next.categories, c);
    return take(std::move(next));
}

std::string CatalogEditor::removeCategory(const std::string& id)
{
    if (!m_catalog.category(id))
    {
        return "there is no category " + id;
    }

    Catalog next = m_catalog;
    std::erase_if(next.categories,
                  [&](const Catalog::Category& c)
                  {
                      return c.id == id;
                  });
    return take(std::move(next));
}

std::string CatalogEditor::setCollection(const Catalog::Collection& c)
{
    Catalog next = m_catalog;
    put(next.collections, c);
    return take(std::move(next));
}

std::string CatalogEditor::removeCollection(const std::string& id)
{
    Catalog next = m_catalog;

    if (std::erase_if(next.collections,
                      [&](const Catalog::Collection& c)
                      {
                          return c.id == id;
                      }) == 0)
    {
        return "there is no collection " + id;
    }

    return take(std::move(next));
}

std::string CatalogEditor::setValidity(int days)
{
    if (days < 0 || days > Catalog::kMaxValidDays)
    {
        return "a catalogue can be valid for 1 to " + std::to_string(Catalog::kMaxValidDays) + " days, or for ever";
    }

    m_catalog.validDays = days;

    if (days == 0)
    {
        m_catalog.expires.reset();
    }

    return {};
}

std::int64_t CatalogEditor::nextNumber(const std::string& package, base::TimePoint now) const
{
    const auto* p = m_catalog.find(package);
    const auto before = p ? Grant::parse(p->grant, nullptr) : std::nullopt;
    const std::int64_t clock = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    return std::max(clock, before && couldBe(before->number, now) ? before->number + 1 : 1);
}

std::optional<CatalogEditor::Signed> CatalogEditor::finish(std::string_view secretKey, std::string* why,
                                                           base::TimePoint now)
{
    Catalog next = m_catalog;
    ++next.serial;
    next.issued = seconds(now);

    if (next.validDays > 0)
    {
        next.expires = seconds(now) + std::chrono::hours(24 * next.validDays);
    }

    if (*why = next.problem(); !why->empty())
    {
        return std::nullopt;
    }

    Signed s
    {
        next.dump(),
        {},
        next.serial
    };

    s.signature = Signatures::file(DocumentKind::Catalog, s.json, secretKey);

    if (s.signature.empty())
    {
        *why = "that is no key to approve with";
        return std::nullopt;
    }

    m_catalog = std::move(next);
    return s;
}

} // namespace updraft::publish
