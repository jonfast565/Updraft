#include "updraft/publish/CatalogChanges.h"

#include "CatalogChangesField.h"
#include "CatalogChangesKind.h"
#include "CatalogChangesType.h"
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

const CatalogChangesField kPackage
{
    "package",
    CatalogChangesType::Text,
    true
};

const CatalogChangesField kId
{
    "id",
    CatalogChangesType::Text,
    true
};

const CatalogChangesField kName
{
    "name",
    CatalogChangesType::Text,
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
                { { "text", CatalogChangesType::Text, true }, { "signatures", CatalogChangesType::Text, true } },
                [](const Json& c, E& e, const Judge& j)
                {
                    return e.grant(text(c, "text"), text(c, "signatures"), j.trust, j.now);
                }
            }
        },
        {
            "describe",
            {
                { kPackage, { "fields", CatalogChangesType::Object, true } },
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
                { kId, kName, { "parent", CatalogChangesType::Text, false } },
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
                {
                    kId,
                    kName,
                    { "summary", CatalogChangesType::Text, false },
                    { "packages", CatalogChangesType::List, true }
                },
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
                { { "days", CatalogChangesType::Number, true } },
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

bool fits(const Json& v, CatalogChangesType type)
{
    switch (type)
    {
    case CatalogChangesType::Text:
        return v.isString();
    case CatalogChangesType::Number:
        return v.integer().has_value();
    case CatalogChangesType::Object:
        return v.isObject();
    case CatalogChangesType::List:
        return v.isArray() && std::all_of(v.array().begin(), v.array().end(),
                                          [](const Json& one)
                                          {
                                              return one.isString();
                                          });
    }

    return false;
}

}

std::string CatalogChanges::problem(const Json& c)
{
    const auto kind = c.isObject() ? kinds().find(text(c, "do")) : kinds().end();

    if (kind == kinds().end())
    {
        return "\"" + base::Text::leftUtf16(c["do"].asString(), 40) + "\" is not a change to a catalogue";
    }

    const std::vector<CatalogChangesField>& fields = kind->second.fields;

    for (const CatalogChangesField& f : fields)
    {
        const bool there = c.contains(f.name);

        if (!there && f.needed)
        {
            return kind->first + " needs \"" + f.name + "\"";
        }

        if (there && !fits(c[f.name], f.type))
        {
            return kind->first + ": \"" + f.name + "\" is not valid";
        }
    }

    for (const auto& [name, value] : c.object())
    {
        if (name != "do" && std::ranges::none_of(fields,
                                                 [&, n = name](const CatalogChangesField& f)
                                                 {
                                                     return n == f.name;
                                                 }))
        {
            return kind->first + " has no \"" + name + "\"";
        }
    }

    return {};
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
    const auto fail = [why](std::string text)
    {
        if (why)
        {
            *why = std::move(text);
        }

        return std::nullopt;
    };

    if (!list.isArray() || list.size() == 0 || list.size() > kMax)
    {
        return fail("expected a list of 1 to " + std::to_string(kMax) + " changes");
    }

    CatalogChanges out;

    for (const Json& c : list.array())
    {
        if (std::string bad = problem(c); !bad.empty())
        {
            return fail(std::move(bad));
        }

        out.m_list.push_back(c);
    }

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
