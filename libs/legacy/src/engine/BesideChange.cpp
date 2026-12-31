#include "BesideChange.h"

#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/Setup.h"

namespace updraft::legacy
{

bool BesideChange::handOver(const Product& product, const Offer& offer, const std::string& file, std::string* why)
{
    if (!m_record.remember(product, Attempt::Result::Started, *offer.version, {}, why))
    {
        return false;
    }

    m_common.say("Checking", product, offer);

    Setup setup(m_common.host, m_common.folder);
    bool restart = false;
    std::string failed;

    if (!Files::matches(m_common.host, file, offer.artifact.size, offer.artifact.sha256))
    {
        failed = kChanged;
    }
    else
    {
        m_common.say("Installing", product, offer);
        failed = setup.install(file,
                               {
                                   product.name,
                                   offer.version->toString(),
                                   {},
                                   "install",
                                   m_common.config.applications,
                                   3600,
                                   next(),
                                   offer.artifact.size,
                                   true
                               },
                               &restart);
    }

    if (failed.empty())
    {
        if (failed = proof(next(), *offer.version); !failed.empty())
        {
            setup.putBack();
        }
    }

    if (failed.empty())
    {
        failed = setup.keep();
    }

    if (!failed.empty())
    {
        m_common.host.remove(file);
        return m_record.finished(product, offer, false, failed, why);
    }

    return startNext(product, offer, { "take-over", product.name }, why);
}

} // namespace updraft::legacy
