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

bool InstallerSpec::refuse(std::string* error, const std::string& why)
{
    return Check::fail(error, "installer: " + why);
}

bool InstallerSpec::plainDmg(const Json& o, std::string* error)
{
    for (const char* key : { "args", "success_codes", "reboot_codes", "root", "uninstall", "attended" })
    {
        if (o.contains(key))
        {
            return refuse(error, "a dmg takes no " + std::string(key));
        }
    }

    return true;
}

bool InstallerSpec::readArgs(const Json& o, std::string* error)
{
    if (!o.contains("args"))
    {
        return true;
    }

    if (!o["args"].isArray() || o["args"].size() > size_t(kMaxArgs))
    {
        return refuse(error, "args must be a list of at most " + std::to_string(kMaxArgs) + " strings");
    }

    for (const Json& one : o["args"].array())
    {
        const std::string& arg = one.asString();

        if (!one.isString() || Check::len(arg) > kMaxArgLength || Check::hasNul(arg))
        {
            return refuse(error, "every argument must be a string of at most " + std::to_string(kMaxArgLength) +
                                     " characters");
        }

        if (!Check::placeholdersKnown(arg))
        {
            return refuse(error, "unknown placeholder in '" + arg + "' (only {file} and {root})");
        }

        args.push_back(arg);
    }

    const bool fileNeeded = type == Type::Msi || type == Type::Pkg; // these run a system tool on the file
    if (fileNeeded && !args.empty() && !Text::contains(Text::join(args, " "), "{file}"))
    {
        return refuse(error, typeName(type) + " arguments must contain {file}");
    }

    return true;
}

bool InstallerSpec::readCodes(const Json& o, std::string* error)
{
    if (!Check::readCodes(o, "success_codes", &successCodes) || successCodes.empty())
    {
        return refuse(error, "success_codes must be a list of exit codes");
    }

    if (!Check::readCodes(o, "reboot_codes", &rebootCodes))
    {
        return refuse(error, "reboot_codes must be a list of exit codes");
    }

    if (type == Type::Msi && !o.contains("reboot_codes"))
    {
        rebootCodes = { 3010, 1641 };
    }

    for (const int code : rebootCodes)
    {
        if (std::find(successCodes.begin(), successCodes.end(), code) != successCodes.end())
        {
            return refuse(error, "exit code " + std::to_string(code) + " cannot be both success and reboot");
        }
    }

    return true;
}

// How long it may take, whether somebody has to be there, and where it goes.
bool InstallerSpec::readRun(const Json& o, std::string* error)
{
    if (o.contains("timeout_min"))
    {
        const auto minutes = o["timeout_min"].integer();

        if (!minutes || *minutes < 1 || *minutes > kMaxTimeoutMinutes)
        {
            return refuse(error, "timeout_min must be 1-" + std::to_string(kMaxTimeoutMinutes));
        }

        timeoutMinutes = int(*minutes);
    }

    if (o.contains("attended"))
    {
        if (!o["attended"].isBool())
        {
            return refuse(error, "attended must be true or false");
        }

        attended = o["attended"].asBool();
    }

    if (o.contains("root"))
    {
        root = o["root"].asString();

        if (!o["root"].isString() || !Check::plainPath(root))
        {
            return refuse(error, "root must be a path without '..'");
        }
    }

    return true;
}

bool InstallerSpec::readUninstall(const Json& o, std::string* error)
{
    if (!o.contains("uninstall"))
    {
        return true;
    }

    const Json& from = o["uninstall"];

    if (!from.isObject())
    {
        return refuse(error, "uninstall must be an object");
    }

    Uninstall removal;
    removal.program = from["program"].asString();

    if (from.contains("program") && (!from["program"].isString() || !Check::plainPath(removal.program) ||
                                     !Check::placeholdersKnown(removal.program)))
    {
        return refuse(error, "uninstall program must be a path without '..'");
    }

    if (from.contains("args"))
    {
        if (!from["args"].isArray() || from["args"].size() > size_t(kMaxArgs))
        {
            return refuse(error, "uninstall args must be a list of at most " + std::to_string(kMaxArgs) + " strings");
        }

        if (!Check::readArgs(from["args"], &removal.args))
        {
            return refuse(error, "uninstall arguments must be plain strings (placeholders {file} and {root} only)");
        }
    }

    if (type == Type::Msi && !removal.program.empty())
    {
        return refuse(error, "an msi is removed with msiexec; uninstall takes no program");
    }

    if (type == Type::Msi && !removal.args.empty() && !Text::contains(Text::join(removal.args, " "), "{file}"))
    {
        return refuse(error, "msi uninstall arguments must contain {file}");
    }

    if (type != Type::Msi && removal.program.empty())
    {
        return refuse(error, "uninstall needs the vendor's uninstaller program");
    }

    uninstall = removal;
    return true;
}

bool InstallerSpec::readSigner(const Json& o, std::string* error)
{
    if (!o.contains("signer"))
    {
        return true;
    }

    const Json& from = o["signer"];
    Signer vendor
    {
        from["subject"].asString(),
        from["team_id"].asString()
    };

    if (vendor.subject.empty() && vendor.teamId.empty())
    {
        return refuse(error, "signer needs a subject or a team_id");
    }

    if (Check::len(vendor.subject) > 200 || Check::len(vendor.teamId) > 40)
    {
        return refuse(error, "signer is too long");
    }

    signer = vendor;
    return true;
}

bool InstallerSpec::readLicense(const Json& o, std::string* error)
{
    if (!o.contains("license"))
    {
        return true;
    }

    const Json& from = o["license"];
    License terms
    {
        from["name"].asString(),
        from["text_url"].asString(),
        Text::lower(from["sha256"].asString())
    };

    if (terms.name.empty() || Check::len(terms.name) > 120)
    {
        return refuse(error, "license needs a name of up to 120 characters");
    }

    if (!terms.textUrl.empty() && !Check::pinnedUrl(terms.textUrl))
    {
        return refuse(error, "license text_url must be an https address");
    }

    if (!terms.sha256.empty() && !Check::sha256Hex(terms.sha256))
    {
        return refuse(error, "license sha256 is not a SHA-256");
    }

    license = terms;
    return true;
}

std::optional<InstallerSpec> InstallerSpec::fromJson(const Json& o, std::string* error)
{
    InstallerSpec spec;
    const auto type = typeFromName(o["type"].asString());

    if (!type)
    {
        refuse(error, "unknown type '" + o["type"].asString() + "'");
        return std::nullopt;
    }

    spec.type = *type;

    if (spec.type == Type::Dmg && !plainDmg(o, error)) // no program runs
    {
        return std::nullopt;
    }

    // the first that is wrong is what the publisher hears
    const bool good = spec.readArgs(o, error) && spec.readCodes(o, error) && spec.readRun(o, error) &&
                      spec.readUninstall(o, error) && spec.readSigner(o, error) && spec.readLicense(o, error);
    if (!good)
    {
        return std::nullopt;
    }

    if (spec.type == Type::Custom && spec.args.empty() && o.contains("args"))
    {
        refuse(error, "custom installers take their arguments from args");
        return std::nullopt;
    }

    return spec;
}

Json InstallerSpec::codesJson(const std::vector<int>& codes)
{
    Json array = Json::Array{};

    for (const int code : codes)
    {
        array.push(code);
    }

    return array;
}

Json InstallerSpec::uninstallJson(const Uninstall& removal)
{
    Json json = Json::Object{};

    if (!removal.program.empty())
    {
        json.set("program", removal.program);
    }

    if (!removal.args.empty())
    {
        json.set("args", Check::strings(removal.args));
    }

    return json;
}

Json InstallerSpec::licenseJson(const License& terms)
{
    Json json;

    json.set("name", terms.name);

    if (!terms.textUrl.empty())
    {
        json.set("text_url", terms.textUrl);
    }

    if (!terms.sha256.empty())
    {
        json.set("sha256", terms.sha256);
    }

    return json;
}

Json InstallerSpec::toJson() const
{
    Json json;

    json.set("type", typeName(type)).set("timeout_min", timeoutMinutes);

    if (!args.empty())
    {
        json.set("args", Check::strings(args));
    }

    if (type != Type::Dmg)
    {
        json.set("success_codes", codesJson(successCodes));
    }

    if (!rebootCodes.empty() || type == Type::Msi)
    {
        json.set("reboot_codes", codesJson(rebootCodes));
    }

    if (!root.empty())
    {
        json.set("root", root);
    }

    if (attended)
    {
        json.set("attended", true);
    }

    if (uninstall)
    {
        json.set("uninstall", uninstallJson(*uninstall));
    }

    if (signer)
    {
        json.set("signer", Json().set("subject", signer->subject).set("team_id", signer->teamId));
    }

    if (license)
    {
        json.set("license", licenseJson(*license));
    }

    return json;
}

} // namespace updraft
