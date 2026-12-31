#include "updraft/agent_install/ApprovedPackage.h"

#include "updraft/github/ReleaseDocuments.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/model/Manifest.h"

namespace updraft::agent
{

using base::Error;

void ApprovedPackage::find(const Wanted& wanted, const Done& done) const
{
    const auto onFound = [self = *this, wanted, done](const base::Result<Release>& release)
    {
        return release ? self.onRelease(wanted, *release, done) : done(release.error());
    };

    m_source.releaseByTag(wanted.product, wanted.repo, wanted.tag, onFound);
}

void ApprovedPackage::onRelease(const Wanted& wanted, const Release& release, const Done& done) const
{
    const auto [manifest, signature] = ReleaseDocuments::of(release, wanted.product);

    if (!manifest || !signature)
    {
        return done(Error(Error::Kind::NotFound, "release " + wanted.version + " has no approved manifest"));
    }

    const auto onManifest =
        [self = *this, wanted, release, done, sig = *signature](const base::Result<std::string>& bytes)
    {
        if (!bytes)
        {
            return done(bytes.error());
        }

        const auto onSignature = [self, wanted, release, done, text = *bytes](const base::Result<std::string>& said)
        {
            return said ? done(self.read(wanted, release, text, *said)) : done(said.error());
        };

        self.m_source.fetchAsset(sig, onSignature);
    };

    m_source.fetchAsset(*manifest, onManifest);
}

// The signature is checked over the raw bytes before the manifest is parsed.
base::Result<ApprovedPackage::Found> ApprovedPackage::read(const Wanted& wanted, const Release& release,
                                                           const std::string& manifest,
                                                           const std::string& signature) const
{
    if (const std::string bad = m_verify(manifest, signature); !bad.empty())
    {
        return Error(Error::Kind::Signature, "manifest signature: " + bad);
    }

    std::string why;
    const auto parsed = Manifest::fromJson(manifest, &why);

    if (!parsed)
    {
        return Error(Error::Kind::Parse, "manifest invalid: " + why);
    }

    if (parsed->product != wanted.product || parsed->version.toString() != wanted.version)
    {
        return Error(Error::Kind::Parse, "the manifest is of another release");
    }

    const Artifact* artifact = parsed->artifactFor(wanted.platform);
    const ReleaseAsset* asset = artifact && !artifact->external() ? release.asset(artifact->asset) : nullptr;

    if (!asset)
    {
        return Error(Error::Kind::NotFound, "release " + wanted.version + " has nothing for " + wanted.platform);
    }

    return Found
    {
        *asset,
        *artifact
    };
}

} // namespace updraft::agent
