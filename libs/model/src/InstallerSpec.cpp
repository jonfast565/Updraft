#include "updraft/model/InstallerSpec.h"

#include "Check.h"
#include "TypeName.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Text;

namespace
{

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

}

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

} // namespace updraft
