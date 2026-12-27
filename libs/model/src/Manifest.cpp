#include "updraft/model/Manifest.h"

#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Text;

namespace
{

// The checks a manifest's strings and numbers must pass.
class Check
{
public:
    static bool fail(std::string* error, std::string msg)
    {
        if (error)
        {
            *error = std::move(msg);
        }

        return false;
    }

    static bool sha256Hex(std::string_view s)
    {
        return s.size() == 64 && std::all_of(s.begin(), s.end(),
                                             [](char c)
                                             {
                                                 return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                             });
    }

    static bool safeAssetName(std::string_view s)
    {
        return !s.empty() && s.find('/') == std::string_view::npos && s.find('\\') == std::string_view::npos &&
               s != "." && s != "..";
    }

    // https, a host, no credentials or fragment: a pinned download is fetched without sending anything but a plain GET.
    static bool pinnedUrl(std::string_view s)
    {
        const auto u = base::Url::parse(s);

        if (!u || s.size() > 2048)
        {
            return false;
        }

        const bool loopback = u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost" ||
                                                        u->host() == "[::1]"); // a local mirror, as with report.url
        return (u->scheme() == "https" || loopback) && !u->host().empty() && u->userInfo().empty() && !u->hasFragment();
    }

    // Only {file} and {root} may appear in braces.
    static bool placeholdersKnown(std::string_view arg)
    {
        for (std::size_t open = arg.find('{'); open != std::string_view::npos; open = arg.find('{', open + 1))
        {
            const std::size_t close = arg.find('}', open);

            if (close == std::string_view::npos)
            {
                return true;
            }

            const std::string_view name = arg.substr(open + 1, close - open - 1);
            if (name != "file" && name != "root")
            {
                return false;
            }
        }

        return true;
    }

    static bool hasNul(std::string_view s) { return s.find('\0') != std::string_view::npos; }

    static std::size_t len(std::string_view s) { return Text::utf16Length(s); }

    // A path given by the publisher: not empty, bounded, no "..", no NUL.
    static bool plainPath(std::string_view s)
    {
        return !s.empty() && len(s) <= 260 && !Text::contains(s, "..") && !hasNul(s);
    }

    static bool readCodes(const Json& o, std::string_view key, std::vector<int>* out)
    {
        if (!o.contains(key))
        {
            return true;
        }

        const Json& v = o[key];

        if (!v.isArray() || v.size() > 16)
        {
            return false;
        }

        out->clear();

        for (const Json& c : v.array())
        {
            const auto code = c.integer();

            if (!code || *code < 0 || *code > 65535 || std::find(out->begin(), out->end(), int(*code)) != out->end())
            {
                return false;
            }

            out->push_back(int(*code));
        }

        return true;
    }

    static bool readArgs(const Json& v, std::vector<std::string>* out)
    {
        for (const Json& a : v.array())
        {
            const std::string& arg = a.asString();

            if (!a.isString() || len(arg) > InstallerSpec::kMaxArgLength || hasNul(arg) || !placeholdersKnown(arg))
            {
                return false;
            }

            out->push_back(arg);
        }

        return true;
    }

    static Json strings(const std::vector<std::string>& l)
    {
        Json a = Json::Array{};

        for (const std::string& s : l)
        {
            a.push(s);
        }

        return a;
    }
};

struct TypeName
{
    InstallerSpec::Type type;
    const char* name;
};

const TypeName kTypes[] =
{
    {
        InstallerSpec::Type::Msi,
        "msi"
    },
    {
        InstallerSpec::Type::Nsis,
        "nsis"
    },
    {
        InstallerSpec::Type::Inno,
        "inno"
    },
    {
        InstallerSpec::Type::Pkg,
        "pkg"
    },
    {
        InstallerSpec::Type::Dmg,
        "dmg"
    },
    {
        InstallerSpec::Type::Qtifw,
        "qtifw"
    },
    {
        InstallerSpec::Type::Custom,
        "custom"
    }
};

} // namespace

std::string InstallerSpec::typeName(Type t)
{
    for (const TypeName& n : kTypes)
    {
        if (n.type == t)
        {
            return n.name;
        }
    }

    return {};
}

std::optional<InstallerSpec::Type> InstallerSpec::typeFromName(std::string_view name)
{
    for (const TypeName& n : kTypes)
    {
        if (name == n.name)
        {
            return n.type;
        }
    }

    return std::nullopt;
}

std::optional<InstallerSpec> InstallerSpec::fromJson(const Json& o, std::string* error)
{
    const auto bad = [&](const std::string& why)
    {
        Check::fail(error, "installer: " + why);
        return std::optional<InstallerSpec>();
    };

    const std::string maxArgs = std::to_string(kMaxArgs);
    InstallerSpec s;
    const auto type = typeFromName(o["type"].asString());

    if (!type)
    {
        return bad("unknown type '" + o["type"].asString() + "'");
    }

    s.type = *type;

    if (s.type == Type::Dmg) // no program runs
    {
        for (const char* key : { "args", "success_codes", "reboot_codes", "root", "uninstall", "attended" })
        {
            if (o.contains(key))
            {
                return bad("a dmg takes no " + std::string(key));
            }
        }
    }

    if (o.contains("args"))
    {
        if (!o["args"].isArray() || o["args"].size() > size_t(kMaxArgs))
        {
            return bad("args must be a list of at most " + maxArgs + " strings");
        }

        for (const Json& a : o["args"].array())
        {
            const std::string& arg = a.asString();

            if (!a.isString() || Check::len(arg) > kMaxArgLength || Check::hasNul(arg))
            {
                return bad("every argument must be a string of at most " + std::to_string(kMaxArgLength) +
                           " characters");
            }

            if (!Check::placeholdersKnown(arg))
            {
                return bad("unknown placeholder in '" + arg + "' (only {file} and {root})");
            }

            s.args.push_back(arg);
        }
    }

    const bool fileNeeded = s.type == Type::Msi || s.type == Type::Pkg; // these run a system tool on the file
    if (fileNeeded && !s.args.empty() && !Text::contains(Text::join(s.args, " "), "{file}"))
    {
        return bad(typeName(s.type) + " arguments must contain {file}");
    }

    if (!Check::readCodes(o, "success_codes", &s.successCodes) || s.successCodes.empty())
    {
        return bad("success_codes must be a list of exit codes");
    }

    if (!Check::readCodes(o, "reboot_codes", &s.rebootCodes))
    {
        return bad("reboot_codes must be a list of exit codes");
    }

    if (s.type == Type::Msi && !o.contains("reboot_codes"))
    {
        s.rebootCodes = { 3010, 1641 };
    }

    for (int c : s.rebootCodes)
    {
        if (std::find(s.successCodes.begin(), s.successCodes.end(), c) != s.successCodes.end())
        {
            return bad("exit code " + std::to_string(c) + " cannot be both success and reboot");
        }
    }

    if (o.contains("timeout_min"))
    {
        const auto t = o["timeout_min"].integer();

        if (!t || *t < 1 || *t > kMaxTimeoutMinutes)
        {
            return bad("timeout_min must be 1-" + std::to_string(kMaxTimeoutMinutes));
        }

        s.timeoutMinutes = int(*t);
    }

    if (o.contains("attended"))
    {
        if (!o["attended"].isBool())
        {
            return bad("attended must be true or false");
        }

        s.attended = o["attended"].asBool();
    }

    if (o.contains("root"))
    {
        s.root = o["root"].asString();

        if (!o["root"].isString() || !Check::plainPath(s.root))
        {
            return bad("root must be a path without '..'");
        }
    }

    if (o.contains("uninstall"))
    {
        if (!o["uninstall"].isObject())
        {
            return bad("uninstall must be an object");
        }

        const Json& g = o["uninstall"];
        Uninstall u;
        u.program = g["program"].asString();

        if (g.contains("program") &&
            (!g["program"].isString() || !Check::plainPath(u.program) || !Check::placeholdersKnown(u.program)))
        {
            return bad("uninstall program must be a path without '..'");
        }

        if (g.contains("args"))
        {
            if (!g["args"].isArray() || g["args"].size() > size_t(kMaxArgs))
            {
                return bad("uninstall args must be a list of at most " + maxArgs + " strings");
            }

            if (!Check::readArgs(g["args"], &u.args))
            {
                return bad("uninstall arguments must be plain strings (placeholders {file} and {root} only)");
            }
        }

        if (s.type == Type::Msi && !u.program.empty())
        {
            return bad("an msi is removed with msiexec; uninstall takes no program");
        }

        if (s.type == Type::Msi && !u.args.empty() && !Text::contains(Text::join(u.args, " "), "{file}"))
        {
            return bad("msi uninstall arguments must contain {file}");
        }

        if (s.type != Type::Msi && u.program.empty())
        {
            return bad("uninstall needs the vendor's uninstaller program");
        }

        s.uninstall = u;
    }

    if (o.contains("signer"))
    {
        const Json& g = o["signer"];
        Signer sg
        {
            g["subject"].asString(),
            g["team_id"].asString()
        };

        if (sg.subject.empty() && sg.teamId.empty())
        {
            return bad("signer needs a subject or a team_id");
        }

        if (Check::len(sg.subject) > 200 || Check::len(sg.teamId) > 40)
        {
            return bad("signer is too long");
        }

        s.signer = sg;
    }

    if (o.contains("license"))
    {
        const Json& g = o["license"];
        License l
        {
            g["name"].asString(),
            g["text_url"].asString(),
            Text::lower(g["sha256"].asString())
        };

        if (l.name.empty() || Check::len(l.name) > 120)
        {
            return bad("license needs a name of up to 120 characters");
        }

        if (!l.textUrl.empty() && !Check::pinnedUrl(l.textUrl))
        {
            return bad("license text_url must be an https address");
        }

        if (!l.sha256.empty() && !Check::sha256Hex(l.sha256))
        {
            return bad("license sha256 is not a SHA-256");
        }

        s.license = l;
    }

    if (s.type == Type::Custom && s.args.empty() && o.contains("args"))
    {
        return bad("custom installers take their arguments from args");
    }

    return s;
}

Json InstallerSpec::toJson() const
{
    Json o;
    o.set("type", typeName(type)).set("timeout_min", timeoutMinutes);

    if (!args.empty())
    {
        o.set("args", Check::strings(args));
    }

    const auto codes = [](const std::vector<int>& l)
    {
        Json a = Json::Array{};

        for (int c : l)
        {
            a.push(c);
        }

        return a;
    };

    if (type != Type::Dmg)
    {
        o.set("success_codes", codes(successCodes));
    }

    if (!rebootCodes.empty() || type == Type::Msi)
    {
        o.set("reboot_codes", codes(rebootCodes));
    }

    if (!root.empty())
    {
        o.set("root", root);
    }

    if (attended)
    {
        o.set("attended", true);
    }

    if (uninstall)
    {
        Json u = Json::Object{};

        if (!uninstall->program.empty())
        {
            u.set("program", uninstall->program);
        }

        if (!uninstall->args.empty())
        {
            u.set("args", Check::strings(uninstall->args));
        }

        o.set("uninstall", u);
    }

    if (signer)
    {
        Json g;
        g.set("subject", signer->subject).set("team_id", signer->teamId);
        o.set("signer", g);
    }

    if (license)
    {
        Json l;
        l.set("name", license->name);

        if (!license->textUrl.empty())
        {
            l.set("text_url", license->textUrl);
        }

        if (!license->sha256.empty())
        {
            l.set("sha256", license->sha256);
        }

        o.set("license", l);
    }

    return o;
}

namespace
{

// One artifacts[] entry; nullopt with *error set when it is invalid.
std::optional<Artifact> parseArtifact(const Json& a, std::string* error)
{
    Artifact art;
    art.platform = a["platform"].asString();
    art.asset = a["asset"].asString();
    art.url = a["url"].asString();

    if (a.contains("installer"))
    {
        std::string why;
        art.installer = InstallerSpec::fromJson(a["installer"], &why);

        if (!art.installer)
        {
            Check::fail(error, "manifest: '" + art.platform + "': " + why);
            return std::nullopt;
        }

        if (art.installer->type == InstallerSpec::Type::Dmg && !art.platform.starts_with("macos-"))
        {
            Check::fail(error, "manifest: '" + art.platform + "': a dmg is for macos only");
            return std::nullopt;
        }
    }

    art.size = a["size"].integer().value_or(-1);
    art.sha256 = Text::lower(a["sha256"].asString());
    art.requiresReboot = a["requires_reboot"].asBool(false);

    for (const Json& d : a["delta_from"].array())
    {
        DeltaRef ref;
        const auto from = base::Version::parse(d["version"].asString());
        ref.asset = d["asset"].asString();
        ref.size = d["size"].integer().value_or(-1);
        ref.sha256 = Text::lower(d["sha256"].asString());

        if (!from || !Check::safeAssetName(ref.asset) || ref.size <= 0 || !Check::sha256Hex(ref.sha256))
        {
            Check::fail(error, "manifest: invalid delta entry for '" + art.platform + "'");
            return std::nullopt;
        }

        ref.from = *from;

        if (art.deltaFrom(ref.from))
        {
            Check::fail(error, "manifest: duplicate delta from " + ref.from.toString() + " for '" + art.platform + "'");
            return std::nullopt;
        }

        art.deltas.push_back(ref);
    }

    // A package is a hosted asset. A vendor installer is either a hosted asset or a pinned https url, never both.
    const bool nameOk = art.external() ? (Check::safeAssetName(art.asset) != Check::pinnedUrl(art.url) &&
                                          (art.asset.empty() || art.url.empty()))
                                       : (Check::safeAssetName(art.asset) && art.url.empty());
    if (art.platform.empty() || !nameOk || art.size <= 0 || !Check::sha256Hex(art.sha256) ||
        (art.external() && a["delta_from"].size() > 0))
    {
        Check::fail(error, "manifest: invalid artifact entry for '" + art.platform + "'");
        return std::nullopt;
    }

    return art;
}

} // namespace

std::optional<Manifest> Manifest::fromJson(std::string_view json, std::string* error)
{
    const auto fail = [&](const std::string& why)
    {
        Check::fail(error, "manifest: " + why);
        return std::optional<Manifest>();
    };

    std::string perr;
    const auto doc = Json::parse(json, &perr);

    if (!doc || !doc->isObject())
    {
        return fail("invalid JSON: " + (doc ? std::string("not an object") : perr));
    }

    const Json& o = *doc;
    Manifest m;
    m.product = o["product"].asString();

    if (m.product.empty())
    {
        return fail("missing product");
    }

    const auto v = base::Version::parse(o["version"].asString());

    if (!v)
    {
        return fail("invalid version");
    }

    m.version = *v;

    if (o.contains("released"))
    {
        m.released = base::LocalTime::parse(o["released"].asString());

        if (!m.released)
        {
            return fail("invalid released timestamp");
        }
    }

    if (o.contains("min_agent"))
    {
        m.minAgent = base::Version::parse(o["min_agent"].asString());

        if (!m.minAgent)
        {
            return fail("invalid min_agent");
        }
    }

    m.notesMarkdown = o["notes_md"].asString();
    const auto range = base::VersionRange::parse(o["upgrade_from"].asString());

    if (!range)
    {
        return fail("invalid upgrade_from");
    }

    m.upgradeFrom = *range;
    m.downgradeAllowed = o["downgrade_allowed"].asBool(false); // opt-in: gates manual downgrades only
    m.undoAllowed = o["undo_allowed"].asBool(true);            // opt-out: see Manifest.h

    if (o["artifacts"].size() == 0 || !o["artifacts"].isArray())
    {
        return fail("no artifacts");
    }

    for (const Json& a : o["artifacts"].array())
    {
        auto art = parseArtifact(a, error);

        if (!art)
        {
            return std::nullopt;
        }

        if (m.artifactFor(art->platform))
        {
            return fail("duplicate platform '" + art->platform + "'");
        }

        m.artifacts.push_back(std::move(*art));
    }

    return m;
}

const Artifact* Manifest::artifactFor(std::string_view platformId) const
{
    for (const Artifact& a : artifacts)
    {
        if (a.platform == platformId)
        {
            return &a;
        }
    }

    return nullptr;
}

} // namespace updraft
