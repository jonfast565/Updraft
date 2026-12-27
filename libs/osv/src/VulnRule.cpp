#include "updraft/osv/VulnRule.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/PackageVersion.h"
#include "updraft/fleet/Packages.h"
#include "updraft/fleet/RuleLanguage.h"

#include <algorithm>

namespace updraft::osv
{

using base::Text;
using Scheme = fleet::PackageVersion::Scheme;

namespace
{

// The distributions whose packages an agent reports, and how their /etc/os-release names a release.
struct Distribution
{
    const char *ecosystem, *before, *after;
    Scheme scheme;
};

const Distribution kDistributions[] =
{
    {
        "Debian",
        "Debian GNU/Linux ",
        " ",
        Scheme::Debian
    },
    {
        "Ubuntu",
        "Ubuntu ",
        "",
        Scheme::Debian
    },
    {
        "AlmaLinux",
        "AlmaLinux ",
        ".",
        Scheme::Rpm
    },
    {
        "Rocky Linux",
        "Rocky Linux ",
        ".",
        Scheme::Rpm
    },
    {
        "openSUSE",
        "openSUSE ",
        "",
        Scheme::Rpm
    },
    {
        "SUSE",
        "SUSE ",
        "",
        Scheme::Rpm
    }
};

const Distribution* distribution(const std::string& ecosystem)
{
    const std::string name = ecosystem.substr(0, ecosystem.find(':'));
    for (const Distribution& d : kDistributions)
    {
        if (name == d.ecosystem)
        {
            return &d;
        }
    }

    return nullptr;
}

std::optional<int> semantic(const std::string& a, const std::string& b)
{
    const auto va = base::Version::parse(a), vb = base::Version::parse(b);
    return va && vb ? std::optional(base::Version::compare(*va, *vb)) : std::nullopt;
}

} // namespace

std::optional<std::string> VulnRule::systemOf(const std::string& ecosystem)
{
    const Distribution* d = distribution(ecosystem);
    const std::size_t colon = ecosystem.find(':');

    if (!d || colon == std::string::npos)
    {
        return std::nullopt;
    }

    std::string release = ecosystem.substr(colon + 1);

    if (d->ecosystem == std::string("Ubuntu") && release.ends_with(":LTS"))
    {
        release.resize(release.size() - 4);
    }

    const auto ok = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == ' ' ||
               c == '-';
    };

    if (release.empty() || release.size() > 60 || !std::all_of(release.begin(), release.end(), ok))
    {
        return std::nullopt;
    }

    return d->before + release + d->after;
}

std::optional<Exposure::Order> VulnRule::orderFor(const Subject& s)
{
    if (s.product)
    {
        return Exposure::Order(semantic);
    }

    const Distribution* d = distribution(s.ecosystem);

    if (!d)
    {
        return std::nullopt;
    }

    return Exposure::Order(
        [scheme = d->scheme](const std::string& a, const std::string& b)
        {
            return fleet::PackageVersion::compare(scheme, a, b);
        });
}

// The same every time, so a newer rule replaces the older one.
std::string VulnRule::idFor(const Subject& s)
{
    std::string id = "vuln-" + Text::lower(s.name + (s.product ? std::string() : "-" + s.ecosystem) +
                                           (s.group.empty() ? std::string() : "-" + s.group));
    bool exact = true;

    for (char& c : id)
    {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-')
        {
            continue;
        }

        exact = exact && c == ':';
        c = '_';
    }

    if (exact && id.size() <= 40)
    {
        return id;
    }

    return id.substr(0, 31) + "-" +
           base::Crypto::toHex(base::Crypto::sha256(s.name + '\n' + s.ecosystem + '\n' + s.group)).substr(0, 8);
}

std::string VulnRule::condition(const Subject& s, const std::vector<Exposure::Span>& safe)
{
    const std::string path = s.product ? "product." + s.name + ".installed" : "package." + s.name + ".version";
    const auto written = [&](const std::string& v)
    {
        return s.product ? base::Version::parse(v)->toString() : "\"" + v + "\"";
    };

    std::vector<std::string> parts;

    if (!s.product)
    {
        parts.push_back("not os.version startswith \"" + *systemOf(s.ecosystem) + "\"");
        parts.push_back("package." + s.name + ".state == \"absent\"");
    }

    for (const Exposure::Span& span : safe)
    {
        std::vector<std::string> both;

        if (span.from)
        {
            both.push_back(path + (span.from->after ? " > " : " >= ") + written(span.from->version));
        }

        if (span.to)
        {
            both.push_back(path + (span.to->after ? " <= " : " < ") + written(span.to->version));
        }

        parts.push_back(both.size() == 2 ? "(" + both[0] + " and " + both[1] + ")" : both.at(0));
    }

    return Text::join(parts, "\n  or ");
}

std::string VulnRule::listOf(const std::vector<std::string>& ids)
{
    constexpr std::size_t kShown = 30;
    const std::vector<std::string> shown(ids.begin(), ids.begin() + std::ptrdiff_t(std::min(ids.size(), kShown)));
    return Text::join(shown, ", ") +
           (ids.size() > kShown ? " and " + std::to_string(ids.size() - kShown) + " more" : std::string());
}

VulnRule::Result VulnRule::make(const Subject& s, const std::vector<Record>& records)
{
    const auto no = [](std::string why)
    {
        Result r;
        r.problem = std::move(why);
        return r;
    };

    if (!fleet::Packages::validName(s.name))
    {
        return no("\"" + s.name + "\" is not a name a rule can use");
    }

    if (!s.product && !systemOf(s.ecosystem))
    {
        return no(
            "--ecosystem must be a distribution and its release, such as Debian:13, Ubuntu:24.04:LTS or AlmaLinux:9");
    }

    Exposure e(s.ecosystem, s.package, *orderFor(s), s.withUnfixed);

    for (const Record& r : records)
    {
        e.add(r);
    }

    if (!e.named())
    {
        return no("no record names " + s.package + " in " + s.ecosystem +
                  (s.product ? std::string() : " (Debian and Ubuntu records use the source package's name)"));
    }

    Result out;
    std::string comment;
    const auto say = [&](const std::string& line)
    {
        comment += "# " + line + "\n";
    };

    const std::string subject = s.name == s.package ? s.name : s.name + " (" + s.package + ")";

    if (!e.covered().empty())
    {
        say(subject + ": " + std::to_string(e.covered().size()) + " with a fix: " + listOf(e.covered()));
    }

    if (!e.unfixed().empty())
    {
        say(std::to_string(e.unfixed().size()) + " without a fix, " +
            (s.withUnfixed ? "which no version passes: " : "not checked: ") + listOf(e.unfixed()));

        if (!s.withUnfixed)
        {
            out.note += subject + ": " + std::to_string(e.unfixed().size()) +
                        " known vulnerabilities have no fix and are not checked\n";
        }
    }

    if (!e.unreadable().empty())
    {
        say(std::to_string(e.unreadable().size()) +
            " with versions that cannot be compared, not checked: " + listOf(e.unreadable()));
        out.note += subject + ": " + std::to_string(e.unreadable().size()) +
                    " record(s) not checked, their versions cannot be compared: " + listOf(e.unreadable()) + "\n";
    }

    if (e.affected().empty())
    {
        out.note += subject + ": no rule, because no record has a fix that can be checked\n";
        return out;
    }

    const auto safe = e.safe();

    if (safe.empty() && s.product)
    {
        return no(subject + ": every version is affected; leave out --unfixed");
    }

    const std::string title = Text::leftUtf16(s.name, 60) +
                              (s.withUnfixed ? ": no known vulnerability" : ": no vulnerability that has a fix");
    out.text = comment + "rule " + idFor(s) + " \"" + title + "\"" +
               (s.group.empty() ? std::string() : " for group \"" + s.group + "\"") + ": " + condition(s, safe) + "\n";

    const auto parsed = fleet::RuleLanguage::parse(out.text);
    if (!parsed.ok())
    {
        return no(subject + ": " + parsed.errors.front().message);
    }

    return out;
}

} // namespace updraft::osv
