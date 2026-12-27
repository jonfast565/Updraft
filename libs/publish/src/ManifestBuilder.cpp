#include "updraft/publish/ManifestBuilder.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/Signatures.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"

namespace updraft::publish
{

using base::Json;
using Kind = base::Error::Kind;

namespace
{

// A file's size and lower-case SHA-256, streamed.
struct Measured
{
    std::int64_t size = 0;
    std::string sha256;

    static std::optional<Measured> of(const std::string& path)
    {
        Measured m;
        const auto digest = base::Sha256::file(path, &m.size);

        if (!digest)
        {
            return std::nullopt;
        }

        m.sha256 = base::Crypto::toHex(*digest);
        return m;
    }
};

} // namespace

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

    if (!m_platforms.insert(info.platform).second)
    {
        return "two packages target " + info.platform;
    }

    const auto m = Measured::of(path);

    if (!m)
    {
        return unreadable(path);
    }

    std::string name;

    if (std::string why = claimName(path, &name); !why.empty())
    {
        return why;
    }

    Json a;
    a.set("platform", info.platform).set("asset", name).set("size", m->size).set("sha256", m->sha256);

    if (m_in.requiresReboot)
    {
        a.set("requires_reboot", true);
    }

    m_artifacts.push_back(std::move(a));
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

    Json a;
    a.set("platform", e.platform).set("installer", e.installer.toJson());

    if (!e.url.empty())
    {
        a.set("url", e.url).set("size", e.size).set("sha256", base::Text::lower(e.sha256));
        m_artifacts.push_back(std::move(a));
        return {};
    }

    const auto m = Measured::of(e.file);

    if (!m)
    {
        return unreadable(e.file);
    }

    std::string name;

    if (std::string why = claimName(e.file, &name); !why.empty())
    {
        return why;
    }

    a.set("asset", name).set("size", m->size).set("sha256", m->sha256);
    m_artifacts.push_back(std::move(a));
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

    const auto m = Measured::of(path);

    if (!m)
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
        entry.set("version", fromVersion).set("asset", name).set("size", m->size).set("sha256", m->sha256);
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
    Json m;
    m.set("product", m_out.product).set("version", m_out.version);
    m.set("released", m_in.released.empty() ? base::Time::toIso(base::Time::now()) : m_in.released);
    m.set("artifacts", m_artifacts)
        .set("downgrade_allowed", m_in.downgradeAllowed)
        .set("undo_allowed", m_in.undoAllowed);

    if (!m_in.notesMarkdown.empty())
    {
        m.set("notes_md", m_in.notesMarkdown);
    }

    if (!m_in.minAgent.empty())
    {
        m.set("min_agent", m_in.minAgent);
    }

    if (!m_in.upgradeFrom.empty())
    {
        m.set("upgrade_from", m_in.upgradeFrom);
    }

    return m;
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

    ManifestBuilder b(in);
    b.m_out.product = in.product;
    b.m_out.version = in.version;
    const auto refuse = [&b](const std::string& why)
    {
        return base::Error
        {
            b.m_kind,
            why
        };
    };

    for (const std::string& path : in.packages)
    {
        if (std::string why = b.addPackage(path); !why.empty())
        {
            return refuse(why);
        }
    }

    for (const ExternalInput& e : in.externals)
    {
        if (std::string why = b.addExternal(e); !why.empty())
        {
            return refuse(why);
        }
    }

    for (const auto& [from, path] : in.deltas)
    {
        if (std::string why = b.addDelta(from, path); !why.empty())
        {
            return refuse(why);
        }
    }

    b.m_out.json = b.document().dump(4) + "\n";

    std::string why;
    if (!Manifest::fromJson(b.m_out.json, &why))
    {
        return base::Error
        {
            Kind::Parse,
            "the manifest would be refused by agents: " + why
        };
    }

    b.m_out.signature = Signatures::file(DocumentKind::Release, b.m_out.json, secretKey);

    if (b.m_out.signature.empty())
    {
        return base::Error
        {
            Kind::Signature,
            "it could not be approved: is the key a valid 64-byte Ed25519 secret key?"
        };
    }

    return std::move(b.m_out);
}

} // namespace updraft::publish
