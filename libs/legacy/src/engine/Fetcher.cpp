#include "Fetcher.h"

#include "updraft/legacy/Address.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/Release.h"
#include "updraft/model/InstallPermit.h"

namespace updraft::legacy
{

Fetcher::Fetcher(Common& common, OfferFinder& offerFinder)
    : m_common(common),
      m_offerFinder(offerFinder)
{}

std::string Fetcher::fetch(const Product& product, const Offer& offer, std::string* file) const
{
    const Paths paths = m_common.host.paths();
    const std::string work = paths.join(m_common.folder, "work");

    if (!m_common.host.makeFolder(work))
    {
        return "Cannot create " + work;
    }

    // a short name of our own: COMMAND.COM cannot start a long one
    *file = paths.join(work, "package" + Paths::extension(OfferFinder::fileName(offer.artifact)));

    if (m_common.takesOver && Files::matches(m_common.host, *file, offer.artifact.size, offer.artifact.sha256))
    {
        return {}; // the client before fetched it
    }

    m_common.host.remove(*file);
    m_common.say(m_common.config.updates.kind() == Address::Kind::Folder ? "Copying" : "Downloading", product, offer);

    std::string why;
    Address from;

    if (offer.artifact.url.empty())
    {
        from = Release::folder(m_common.config, product, *offer.version).under(offer.artifact.asset);
    }
    else if (why = m_offerFinder.vendorAddress(offer.artifact, &from); !why.empty())
    {
        return why;
    }

    if (!offer.artifact.url.empty())
    {
        const auto servers = InstallPermit::servers(m_offerFinder.permitFacts(offer.artifact, product));

        if (servers.empty())
        {
            return "Not allowed for this computer: nobody named a server for its download"; // none would mean any
        }

        from.stayOn(servers);
    }

    return Files::copyChecked(m_common.host, from, *file, offer.artifact.size, offer.artifact.sha256, &why)
               ? std::string()
               : why;
}

} // namespace updraft::legacy
