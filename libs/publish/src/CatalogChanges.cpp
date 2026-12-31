#include "updraft/publish/CatalogChanges.h"

#include "CatalogChangesKind.h"
#include "ChangeField.h"
#include "Judge.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <map>

namespace updraft::publish
{

using base::Json;

namespace
{

const std::string& text(const Json& c, const char* name)
{
    return c[name].asString();
}

std::vector<std::string> words(const Json& list)
{
    std::vector<std::string> out;

    for (const Json& v : list.array())
    {
        out.push_back(v.asString());
    }

    return out;
}

const ChangeField kPackage
{
    "package",
    ChangeType::Text,
    true
};

const ChangeField kId
{
    "id",
    ChangeType::Text,
    true
};

const ChangeField kName
{
    "name",
    ChangeType::Text,
    true
};

const std::map<std::string, CatalogChangesKind>& kinds()
{
    using E = CatalogEditor;

    static const std::map<std::string, CatalogChangesKind> all
    {
        {
            "grant",
            {
                { { "text", ChangeType::Text, true }, { "signatures", ChangeType::Text, true } },
                [](const Json& c, E& e, const Judge& j)
                {
                    return e.grant(text(c, "text"), text(c, "signatures"), j.trust, j.now);
                }
            }
        },
        {
            "describe",
            {
                { kPackage, { "fields", ChangeType::Object, true } },
                [](const Json& c, E& e, const Judge&)
                {
                    return e.describe(text(c, "package"), c["fields"]);
                }
            }
        },
        {
            "remove",
            {
                { kPackage },
                [](const Json& c, E& e, const Judge&)
                {
                    return e.remove(text(c, "package"));
                }
            }
        },
        {
            "category",
            {
                { kId, kName, { "parent", ChangeType::Text, false } },
                [](const Json& c, E& e, const Judge&)
                {
                    return e.setCategory({ text(c, "id"), text(c, "name"), text(c, "parent") });
                }
            }
        },
        {
            "remove-category",
            {
                { kId },
                [](const Json& c, E& e, const Judge&)
                {
                    return e.removeCategory(text(c, "id"));
                }
            }
        },
        {
            "collection",
            {
                { kId, kName, { "summary", ChangeType::Text, false }, { "packages", ChangeType::List, true } },
                [](const Json& c, E& e, const Judge&)
                {
                    return e.setCollection({ text(c, "id"), text(c, "name"), text(c, "summary"), words(c["packages"]) });
                }
            }
        },
        {
            "remove-collection",
            {
                { kId },
                [](const Json& c, E& e, const Judge&)
                {
                    return e.removeCollection(text(c, "id"));
                }
            }
        },
        {
            "expire",
            {
                { { "days", ChangeType::Number, true } },
                [](const Json& c, E& e, const Judge&)
                {
                    return e.setValidity(int(std::clamp<std::int64_t>(c["days"].asInt(-1), -1, INT32_MAX)));
                }
            }
        },
        {
            "resign",
            {
                {},
                [](const Json&, E&, const Judge&)
                {
                    return std::string();
                }
            }
        }, // signs what is there once more
    };

    return all;
}

}

std::string CatalogChanges::problem(const Json& c)
{
    const auto kind = c.isObject() ? kinds().find(text(c, "do")) : kinds().end();

    if (kind == kinds().end())
    {
        return "\"" + base::Text::leftUtf16(c["do"].asString(), 40) + "\" is not a change to a catalogue";
    }

    return ChangeField::problem(c, kind->first, kind->second.fields);
}

// What it is about, in a few words.
std::string CatalogChanges::about(const Json& c)
{
    const std::string& what = text(c, "do");

    if (what == "grant")
    {
        const auto grant = Grant::parse(text(c, "text"), nullptr);

        return !grant ? what : (grant->kind == Grant::Kind::Withdrawn ? "withdraw " : "grant ") + grant->package;
    }

    std::vector<std::string> names;

    for (const auto& [name, value] : c["fields"].object())
    {
        names.push_back(name);
    }

    const std::string of = c.contains("package") ? text(c, "package")
                           : c.contains("id")    ? text(c, "id")
                           : c.contains("days")  ? std::to_string(c["days"].asInt())
                                                 : std::string();

    return what + (of.empty() ? "" : " " + of) + (names.empty() ? "" : " (" + base::Text::join(names, ", ") + ")");
}

std::optional<CatalogChanges> CatalogChanges::parse(const Json& list, std::string* why)
{
    if (std::string bad = ChangeField::listProblem(list, kMax, &CatalogChanges::problem); !bad.empty())
    {
        if (why)
        {
            *why = std::move(bad);
        }

        return std::nullopt;
    }

    CatalogChanges out;
    out.m_list = list.array();

    return out;
}

std::string CatalogChanges::apply(CatalogEditor* editor, const Trust& trust, base::TimePoint now) const
{
    CatalogEditor next = *editor;

    for (const Json& c : m_list)
    {
        std::string bad = problem(c);

        if (bad.empty())
        {
            bad = kinds().at(text(c, "do")).apply(c, next, { trust, now });
        }

        if (!bad.empty())
        {
            return bad;
        }
    }

    *editor = std::move(next);

    return {};
}

bool CatalogChanges::only(std::string_view what) const
{
    return m_list.size() == 1 && text(m_list[0], "do") == what;
}

std::string CatalogChanges::describe() const
{
    std::vector<std::string> all;

    for (const Json& c : m_list)
    {
        all.push_back(about(c));
    }

    return base::Text::join(all, "; ");
}

} // namespace updraft::publish
