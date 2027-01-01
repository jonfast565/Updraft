#include "updraft/publish/ManifestBuilder.h"

#include "Measured.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Signature.h"
#include "updraft/model/Signatures.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"
#include "updraft/publish/BuiltManifest.h"
#include "updraft/publish/ExternalInput.h"
#include "updraft/publish/ManifestInput.h"

namespace updraft::publish
{

using base::Json;
using Kind = base::Error::Kind;

std::string ManifestBuilder::unreadable(const std::string& path)
{
    m_kind = Kind::Io;
    return "cannot read " + path;
}

std::string ManifestBuilder::claimName(const std::string& path, std::string* name)
{
    *name = base::Fs::utf8(base::Fs::path(path).filename());
    if (!m_assets.insert(*name).second)
    {
        return "duplicate file name " + *name;
    }

    return {};
}

std::string ManifestBuilder::addPackage(const std::string& path)
{
    const auto listing = pkg::Package::inspect(path);

    if (!listing)
    {
        return path + ": " + listing.error().message;
    }

    const auto& info = listing->info;

    if (m_out.product.empty())
    {
        m_out.product = info.product;
        m_out.version = info.version;
    }

    if (info.product != m_out.product || info.version != m_out.version)
    {
        return path + " is " + info.product + " " + info.version + " but the release is " + m_out.product + " " +
               m_out.version + ": one release must hold one product version";
    }

    return addFile(info.platform, path);
}

std::string ManifestBuilder::addWindowsInstaller(const std::string& platform, const std::string& path)
{
    const bool isWindows = platform.starts_with("windows-") || platform == "windowsnt-x86"; // the last for 2000 to 8.1
    if (!isWindows || !path.ends_with(".msi"))
    {
        return path + ": an .msi for a Windows platform is expected";
    }

    return addFile(platform + "-msi", path);
}

std::string ManifestBuilder::addLinuxInstaller(const std::string& platform, const std::string& path)
{
    if (!platform.starts_with("linux-") || !path.ends_with(".deb"))
    {
        return path + ": a .deb for a Linux platform is expected";
    }

    return addFile(platform + "-deb", path);
}

std::string ManifestBuilder::addFile(const std::string& platform, const std::string& path)
{
    if (!m_platforms.insert(platform).second)
    {
        return "two packages target " + platform;
    }

    const auto measured = Measured::of(path);

    if (!measured)
    {
        return unreadable(path);
    }

    std::string name;

    if (std::string why = claimName(path, &name); !why.empty())
    {
        return why;
    }

    Json json;

    json.set("platform", platform).set("asset", name).set("size", measured->size).set("sha256", measured->sha256);

    if (m_in.requiresReboot)
    {
        json.set("requires_reboot", true);
    }

    m_artifacts.push_back(std::move(json));
    m_out.assetNames.push_back(name);
    return {};
}

std::string ManifestBuilder::addExternal(const ExternalInput& e)
{
    if (m_out.product.empty() || !base::Version::parse(m_out.version))
    {
        return "a release of vendor installers needs --product and a valid --version";
    }

    if (e.platform.empty() || !m_platforms.insert(e.platform).second)
    {
        return "two artifacts target '" + e.platform + "'";
    }

    if (e.file.empty() == e.url.empty())
    {
        return e.platform + ": give a file or a url, not both or neither";
    }

    Json json;

    json.set("platform", e.platform).set("installer", e.installer.toJson());

    if (!e.url.empty())
    {
        json.set("url", e.url).set("size", e.size).set("sha256", base::Text::lower(e.sha256));
        m_artifacts.push_back(std::move(json));
        return {};
    }

    const auto measured = Measured::of(e.file);

    if (!measured)
    {
        return unreadable(e.file);
    }

    std::string name;

    if (std::string why = claimName(e.file, &name); !why.empty())
    {
        return why;
    }

    json.set("asset", name).set("size", measured->size).set("sha256", measured->sha256);
    m_artifacts.push_back(std::move(json));
    m_out.assetNames.push_back(name);
    return {};
}

// A delta is listed under the package it rebuilds, found by that package's SHA-256.
std::string ManifestBuilder::addDelta(const std::string& fromVersion, const std::string& path)
{
    if (!base::Version::parse(fromVersion))
    {
        return "delta: '" + fromVersion + "' is not a version";
    }

    const auto di = pkg::Delta::readInfo(path);

    if (!di)
    {
        return path + ": " + di.error().message;
    }

    const auto measured = Measured::of(path);

    if (!measured)
    {
        return unreadable(path);
    }

    std::string name;

    if (std::string why = claimName(path, &name); !why.empty())
    {
        return why;
    }

    for (Json& a : m_artifacts)
    {
        if (a["sha256"].asString() != di->targetSha256)
        {
            continue;
        }

        Json entry;

        entry.set("version", fromVersion)
            .set("asset", name)
            .set("size", measured->size)
            .set("sha256", measured->sha256);

        Json list = a["delta_from"].isArray() ? a["delta_from"] : Json(Json::Array());

        list.push(std::move(entry));
        a.set("delta_from", std::move(list));
        m_out.deltaNames.push_back(name);
        return {};
    }

    return path + " does not rebuild any of the packages in this release";
}

Json ManifestBuilder::document() const
{
    Json json;

    json.set("product", m_out.product).set("version", m_out.version);
    json.set("released", m_in.released.empty() ? base::Time::toIso(base::Time::now()) : m_in.released);
    json.set("artifacts", m_artifacts)
        .set("downgrade_allowed", m_in.downgradeAllowed)
        .set("undo_allowed", m_in.undoAllowed);

    if (!m_in.notesMarkdown.empty())
    {
        json.set("notes_md", m_in.notesMarkdown);
    }

    if (!m_in.minAgent.empty())
    {
        json.set("min_agent", m_in.minAgent);
    }

    if (!m_in.upgradeFrom.empty())
    {
        json.set("upgrade_from", m_in.upgradeFrom);
    }

    return json;
}

base::Result<BuiltManifest> ManifestBuilder::build(const ManifestInput& in, std::string_view secretKey)
{
    if (in.packages.empty() && in.externals.empty())
    {
        return base::Error
        {
            Kind::Parse,
            "no packages given"
        };
    }

    ManifestBuilder builder(in);
    builder.m_out.product = in.product;
    builder.m_out.version = in.version;

    const auto refuse = [&builder](const std::string& why)
    {
        return base::Error
        {
            builder.m_kind,
            why
        };
    };

    for (const std::string& path : in.packages)
    {
        if (std::string why = builder.addPackage(path); !why.empty())
        {
            return refuse(why);
        }
    }

    for (const auto& [platform, path] : in.windowsInstallers)
    {
        if (std::string why = builder.addWindowsInstaller(platform, path); !why.empty())
        {
            return refuse(why);
        }
    }

    for (const auto& [platform, path] : in.linuxInstallers)
    {
        if (std::string why = builder.addLinuxInstaller(platform, path); !why.empty())
        {
            return refuse(why);
        }
    }

    for (const ExternalInput& e : in.externals)
    {
        if (std::string why = builder.addExternal(e); !why.empty())
        {
            return refuse(why);
        }
    }

    for (const auto& [from, path] : in.deltas)
    {
        if (std::string why = builder.addDelta(from, path); !why.empty())
        {
            return refuse(why);
        }
    }

    builder.m_out.json = builder.document().dump(4) + "\n";

    std::string why;
    if (!Manifest::fromJson(builder.m_out.json, &why))
    {
        return base::Error
        {
            Kind::Parse,
            "the manifest would be refused by agents: " + why
        };
    }

    builder.m_out.signature = Signatures::file(DocumentKind::Release, builder.m_out.json, secretKey);

    if (builder.m_out.signature.empty())
    {
        return base::Error
        {
            Kind::Signature,
            "it could not be approved: is the key a valid 64-byte Ed25519 secret key?"
        };
    }

    return std::move(builder.m_out);
}

} // namespace updraft::publish
