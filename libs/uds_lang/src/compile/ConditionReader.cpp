#include "ConditionReader.h"

#include "updraft/uds/Strings.h"

#include <algorithm>
#include <map>
#include <set>
#include <string_view>

namespace updraft::uds
{

std::optional<Cond> ConditionReader::read(const Line& l, const Words& toks, std::size_t from)
{
    // split into || groups, each into && atoms
    std::vector<std::vector<Words>> groups(1, std::vector<Words>(1));

    for (std::size_t i = from; i < toks.size(); ++i)
    {
        if (!toks[i].startsQuoted && toks[i].text == "||")
        {
            groups.emplace_back(1);
            continue;
        }

        if (!toks[i].startsQuoted && toks[i].text == "&&")
        {
            groups.back().emplace_back();
            continue;
        }

        groups.back().back().push_back(toks[i]);
    }

    std::vector<Cond> orTerms;

    for (const auto& andGroup : groups)
    {
        const auto term = parseAll(l, andGroup);

        if (!term)
        {
            return std::nullopt;
        }

        orTerms.push_back(*term);
    }

    return foldList("or", orTerms);
}

std::optional<Cond> ConditionReader::parseAll(const Line& l, const std::vector<Words>& atoms)
{
    std::vector<Cond> terms;

    for (const Words& atom : atoms)
    {
        const auto term = parseAtom(l, atom);

        if (!term)
        {
            return std::nullopt;
        }

        terms.push_back(*term);
    }

    return foldList("and", terms);
}

Cond ConditionReader::foldList(const char* kind, const std::vector<Cond>& terms)
{
    const bool isAnd = std::string_view(kind) == "and";
    base::Json::Array dyn;

    for (const Cond& term : terms)
    {
        if (term.constant && *term.constant != isAnd)
        {
            return { constJson(!isAnd), !isAnd }; // and: false wins; or: true wins
        }

        if (term.constant)
        {
            continue; // neutral element
        }

        dyn.push_back(term.json);
    }

    if (dyn.empty())
    {
        return { constJson(isAnd), isAnd };
    }

    if (dyn.size() == 1)
    {
        return { dyn[0], std::nullopt };
    }

    return { object({ { "k", kind }, { "c", base::Json(std::move(dyn)) } }), std::nullopt };
}

std::optional<Cond> ConditionReader::parseAtom(const Line& l, Words t)
{
    if (t.empty())
    {
        err(l, "empty condition");
        return std::nullopt;
    }

    bool neg = false;

    if (!t[0].startsQuoted && t[0].text == "!")
    {
        neg = true;
        t.erase(t.begin());
    }
    else if (!t[0].startsQuoted && t[0].text.starts_with("!${"))
    {
        neg = true;
        t[0].text.erase(0, 1);
    }

    if (t.empty())
    {
        err(l, "empty condition after '!'");
        return std::nullopt;
    }

    const auto pred = t[0].startsQuoted ? std::nullopt : braced(t[0].text);
    std::optional<Cond> cond = pred ? predicate(l, t, *pred) : comparison(l, t);

    if (!cond || !neg)
    {
        return cond;
    }

    if (cond->constant)
    {
        return Cond
        {
            constJson(!*cond->constant),
            !*cond->constant
        };
    }

    return Cond
    {
        object({ { "k", "not" }, { "c", cond->json } }),
        std::nullopt
    };
}

std::optional<Cond> ConditionReader::predicate(const Line& l, const Words& t, const std::string& n)
{
    static const std::map<std::string, std::string> kSystems =
    {
        {
            "IsWindows",
            "windows"
        },
        {
            "IsMacOS",
            "macos"
        },
        {
            "IsLinux",
            "linux"
        },
        {
            "IsHaiku",
            "haiku"
        },
        {
            "IsRiscOS",
            "riscos"
        }
    };

    if (const auto system = kSystems.find(n); system != kSystems.end())
    {
        if (t.size() != 1)
        {
            err(l, t[1], T::fmt("${%1} takes no argument", { n }));
            return std::nullopt;
        }

        const bool v = m_unit.targetOs == system->second;
        return Cond
        {
            constJson(v),
            v
        };
    }

    if (n == "Silent")
    {
        if (t.size() != 1)
        {
            err(l, t[1], "${Silent} takes no argument");
            return std::nullopt;
        }

        return Cond
        {
            object({ { "k", "pred" }, { "n", "Silent" } }),
            std::nullopt
        };
    }

    if (n == "FileExists" || n == "DirExists")
    {
        if (t.size() != 2)
        {
            err(l, t[0], T::fmt("${%1} takes one path", { n }));
            return std::nullopt;
        }

        if (!checkString(l, t[1], t[1].text))
        {
            return std::nullopt;
        }

        return Cond
        {
            object({ { "k", "pred" }, { "n", n }, { "a", t[1].text } }),
            std::nullopt
        };
    }

    err(l, t[0], T::fmt("undefined constant ${%1}", { n }));
    return std::nullopt;
}

std::optional<Cond> ConditionReader::comparison(const Line& l, const Words& t)
{
    static const std::set<std::string> ops =
    {
        "==", "!=", "<", "<=", ">", ">=", "V==", "V!=", "V<", "V<=", "V>", "V>="
    };

    if (t.size() != 3 || !ops.count(t[1].text))
    {
        err(l, t[0], "expected a condition: value OP value, ${Predicate} [arg], or ! / && / || combinations");
        return std::nullopt;
    }

    if (!checkString(l, t[0], t[0].text) || !checkString(l, t[2], t[2].text))
    {
        return std::nullopt;
    }

    const std::string& cmp = t[1].text;

    Cond cond
    {
        object({ { "k", "cmp" }, { "op", cmp }, { "a", t[0].text }, { "b", t[2].text } }),
        std::nullopt
    };

    if (Strings::hasVariables(t[0].text) || Strings::hasVariables(t[2].text))
    {
        return cond;
    }

    const std::string unescapeLiteral = Strings::unescapeLiteral(t[0].text).value_or(t[0].text);
    const std::string text = Strings::unescapeLiteral(t[2].text).value_or(t[2].text);

    if (!cmp.starts_with('V'))
    {
        const bool order = Strings::compareValues(cmp, unescapeLiteral, text);
        return Cond
        {
            constJson(order),
            order
        };
    }

    const auto order = Strings::compareVersions(cmp, unescapeLiteral, text);

    if (!order)
    {
        err(l, t[1], T::fmt("'%1' or '%2' is not a valid version", { unescapeLiteral, text }));
        return std::nullopt;
    }

    return Cond
    {
        constJson(*order),
        *order
    };
}

base::Json ConditionReader::object(std::initializer_list<std::pair<const char*, base::Json>> entries)
{
    base::Json::Object object;

    for (const auto& [k, v] : entries)
    {
        object[k] = v;
    }

    return base::Json(std::move(object));
}

std::optional<std::string> ConditionReader::braced(const std::string& s)
{
    if (s.size() < 4 || !s.starts_with("${") || s.back() != '}')
    {
        return std::nullopt;
    }

    const std::string part = s.substr(2, s.size() - 3);

    if (!std::all_of(part.begin(), part.end(), T::asciiLetter))
    {
        return std::nullopt;
    }

    return part;
}

} // namespace updraft::uds
