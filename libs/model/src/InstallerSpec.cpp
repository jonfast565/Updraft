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
    InstallerSpec spec;
    const auto type = typeFromName(o["type"].asString());

    if (!type)
    {
        return bad("unknown type '" + o["type"].asString() + "'");
    }

    spec.type = *type;

    if (spec.type == Type::Dmg) // no program runs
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

            spec.args.push_back(arg);
        }
    }

    const bool fileNeeded = spec.type == Type::Msi || spec.type == Type::Pkg; // these run a system tool on the file
    if (fileNeeded && !spec.args.empty() && !Text::contains(Text::join(spec.args, " "), "{file}"))
    {
        return bad(typeName(spec.type) + " arguments must contain {file}");
    }

    if (!Check::readCodes(o, "success_codes", &spec.successCodes) || spec.successCodes.empty())
    {
        return bad("success_codes must be a list of exit codes");
    }

    if (!Check::readCodes(o, "reboot_codes", &spec.rebootCodes))
    {
        return bad("reboot_codes must be a list of exit codes");
    }

    if (spec.type == Type::Msi && !o.contains("reboot_codes"))
    {
        spec.rebootCodes = { 3010, 1641 };
    }

    for (int c : spec.rebootCodes)
    {
        if (std::find(spec.successCodes.begin(), spec.successCodes.end(), c) != spec.successCodes.end())
        {
            return bad("exit code " + std::to_string(c) + " cannot be both success and reboot");
        }
    }

    if (o.contains("timeout_min"))
    {
        const auto timeoutMin = o["timeout_min"].integer();

        if (!timeoutMin || *timeoutMin < 1 || *timeoutMin > kMaxTimeoutMinutes)
        {
            return bad("timeout_min must be 1-" + std::to_string(kMaxTimeoutMinutes));
        }

        spec.timeoutMinutes = int(*timeoutMin);
    }

    if (o.contains("attended"))
    {
        if (!o["attended"].isBool())
        {
            return bad("attended must be true or false");
        }

        spec.attended = o["attended"].asBool();
    }

    if (o.contains("root"))
    {
        spec.root = o["root"].asString();

        if (!o["root"].isString() || !Check::plainPath(spec.root))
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

        const Json& uninstall = o["uninstall"];
        Uninstall otherUninstall;
        otherUninstall.program = uninstall["program"].asString();

        if (uninstall.contains("program") &&
            (!uninstall["program"].isString() || !Check::plainPath(otherUninstall.program) ||
             !Check::placeholdersKnown(otherUninstall.program)))
        {
            return bad("uninstall program must be a path without '..'");
        }

        if (uninstall.contains("args"))
        {
            if (!uninstall["args"].isArray() || uninstall["args"].size() > size_t(kMaxArgs))
            {
                return bad("uninstall args must be a list of at most " + maxArgs + " strings");
            }

            if (!Check::readArgs(uninstall["args"], &otherUninstall.args))
            {
                return bad("uninstall arguments must be plain strings (placeholders {file} and {root} only)");
            }
        }

        if (spec.type == Type::Msi && !otherUninstall.program.empty())
        {
            return bad("an msi is removed with msiexec; uninstall takes no program");
        }

        if (spec.type == Type::Msi && !otherUninstall.args.empty() &&
            !Text::contains(Text::join(otherUninstall.args, " "), "{file}"))
        {
            return bad("msi uninstall arguments must contain {file}");
        }

        if (spec.type != Type::Msi && otherUninstall.program.empty())
        {
            return bad("uninstall needs the vendor's uninstaller program");
        }

        spec.uninstall = otherUninstall;
    }

    if (o.contains("signer"))
    {
        const Json& signer = o["signer"];
        Signer sg
        {
            signer["subject"].asString(),
            signer["team_id"].asString()
        };

        if (sg.subject.empty() && sg.teamId.empty())
        {
            return bad("signer needs a subject or a team_id");
        }

        if (Check::len(sg.subject) > 200 || Check::len(sg.teamId) > 40)
        {
            return bad("signer is too long");
        }

        spec.signer = sg;
    }

    if (o.contains("license"))
    {
        const Json& license = o["license"];
        License otherLicense
        {
            license["name"].asString(),
            license["text_url"].asString(),
            Text::lower(license["sha256"].asString())
        };

        if (otherLicense.name.empty() || Check::len(otherLicense.name) > 120)
        {
            return bad("license needs a name of up to 120 characters");
        }

        if (!otherLicense.textUrl.empty() && !Check::pinnedUrl(otherLicense.textUrl))
        {
            return bad("license text_url must be an https address");
        }

        if (!otherLicense.sha256.empty() && !Check::sha256Hex(otherLicense.sha256))
        {
            return bad("license sha256 is not a SHA-256");
        }

        spec.license = otherLicense;
    }

    if (spec.type == Type::Custom && spec.args.empty() && o.contains("args"))
    {
        return bad("custom installers take their arguments from args");
    }

    return spec;
}

Json InstallerSpec::toJson() const
{
    Json otherJson;
    otherJson.set("type", typeName(type)).set("timeout_min", timeoutMinutes);

    if (!args.empty())
    {
        otherJson.set("args", Check::strings(args));
    }

    const auto codes = [](const std::vector<int>& l)
    {
        Json array = Json::Array{};

        for (int c : l)
        {
            array.push(c);
        }

        return array;
    };

    if (type != Type::Dmg)
    {
        otherJson.set("success_codes", codes(successCodes));
    }

    if (!rebootCodes.empty() || type == Type::Msi)
    {
        otherJson.set("reboot_codes", codes(rebootCodes));
    }

    if (!root.empty())
    {
        otherJson.set("root", root);
    }

    if (attended)
    {
        otherJson.set("attended", true);
    }

    if (uninstall)
    {
        Json object = Json::Object{};

        if (!uninstall->program.empty())
        {
            object.set("program", uninstall->program);
        }

        if (!uninstall->args.empty())
        {
            object.set("args", Check::strings(uninstall->args));
        }

        otherJson.set("uninstall", object);
    }

    if (signer)
    {
        Json json;
        json.set("subject", signer->subject).set("team_id", signer->teamId);
        otherJson.set("signer", json);
    }

    if (license)
    {
        Json json;
        json.set("name", license->name);

        if (!license->textUrl.empty())
        {
            json.set("text_url", license->textUrl);
        }

        if (!license->sha256.empty())
        {
            json.set("sha256", license->sha256);
        }

        otherJson.set("license", json);
    }

    return otherJson;
}

} // namespace updraft
