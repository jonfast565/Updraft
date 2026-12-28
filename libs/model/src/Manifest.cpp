#include "updraft/model/Manifest.h"

#include "Check.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/DeltaRef.h"
#include "updraft/model/InstallerSpec.h"

namespace updraft
{

using base::Json;
using base::Text;

// One artifacts[] entry; nullopt with *error set when it is invalid.
std::optional<Artifact> Manifest::parseArtifact(const Json& a, std::string* error)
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

bool Manifest::readArtifacts(const Json& list, std::string* error)
{
    if (list.size() == 0 || !list.isArray())
    {
        return Check::fail(error, "manifest: no artifacts");
    }

    for (const Json& one : list.array())
    {
        auto artifact = parseArtifact(one, error);

        if (!artifact)
        {
            return false;
        }

        if (artifactFor(artifact->platform))
        {
            return Check::fail(error, "manifest: duplicate platform '" + artifact->platform + "'");
        }

        artifacts.push_back(std::move(*artifact));
    }

    return true;
}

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

    const Json& root = *doc;
    Manifest manifest;
    manifest.product = root["product"].asString();

    if (manifest.product.empty())
    {
        return fail("missing product");
    }

    const auto version = base::Version::parse(root["version"].asString());

    if (!version)
    {
        return fail("invalid version");
    }

    manifest.version = *version;

    if (root.contains("released"))
    {
        manifest.released = base::LocalTime::parse(root["released"].asString());

        if (!manifest.released)
        {
            return fail("invalid released timestamp");
        }
    }

    if (root.contains("min_agent"))
    {
        manifest.minAgent = base::Version::parse(root["min_agent"].asString());

        if (!manifest.minAgent)
        {
            return fail("invalid min_agent");
        }
    }

    manifest.notesMarkdown = root["notes_md"].asString();

    const auto range = base::VersionRange::parse(root["upgrade_from"].asString());

    if (!range)
    {
        return fail("invalid upgrade_from");
    }

    manifest.upgradeFrom = *range;
    manifest.downgradeAllowed = root["downgrade_allowed"].asBool(false); // opt-in: gates manual downgrades only
    manifest.undoAllowed = root["undo_allowed"].asBool(true);            // opt-out: see Manifest.h

    if (!manifest.readArtifacts(root["artifacts"], error))
    {
        return std::nullopt;
    }

    return manifest;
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
