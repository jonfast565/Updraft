#include "updraft/github/ReleaseDocuments.h"

namespace updraft
{

std::string ReleaseDocuments::manifestOf(const std::string& product)
{
    return product + "." + kManifest;
}

ReleaseDocuments ReleaseDocuments::named(const Release& release, const std::string& manifest)
{
    ReleaseDocuments found{ release.asset(manifest), release.asset(manifest + kSignature) };

    return found.there() ? found : ReleaseDocuments();
}

ReleaseDocuments ReleaseDocuments::of(const Release& release, const std::string& product)
{
    const std::string own = manifestOf(product);

    // one of its own that isn't approved yet doesn't make another product's count
    return named(release, release.asset(own) ? own : kManifest);
}

std::vector<ReleaseDocuments> ReleaseDocuments::all(const Release& release)
{
    std::vector<ReleaseDocuments> out;

    for (const ReleaseAsset& asset : release.assets)
    {
        if (asset.name != kManifest && !asset.name.ends_with(manifestOf({})))
        {
            continue;
        }

        if (const ReleaseDocuments found = named(release, asset.name); found.there())
        {
            out.push_back(found);
        }
    }

    return out;
}

} // namespace updraft
