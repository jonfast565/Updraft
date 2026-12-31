#include "FetchPush.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

#include <cstdlib>
#include <string>

bool FetchPush::read()
{
    m_fetch.url = m_p.value("url");

    const auto url = updraft::base::Url::parse(m_fetch.url);
    const std::string path = url ? url->path() : std::string();

    m_fetch.name = m_p.isSet("name") ? m_p.value("name")
                                     : updraft::base::Url::percentDecode(path.substr(path.find_last_of('/') + 1));

    if (m_p.isSet("from-file"))
    {
        return hashLocal(m_p.value("from-file"));
    }

    m_fetch.sha256 = updraft::base::Text::lower(m_p.value("sha256"));
    m_fetch.size = std::atoll(m_p.value("size").c_str());

    if (m_fetch.sha256.empty() || m_fetch.size <= 0)
    {
        return wrong("fetch needs --sha256 HEX and --size BYTES, or --from-file LOCAL_COPY");
    }

    return true;
}

updraft::fleet::BuiltCommand FetchPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildFetch(m_fetch, frame.target, frame.now, frame.last, frame.minutes);
}

bool FetchPush::hashLocal(const std::string& path)
{
    std::int64_t size = 0;
    const auto digest = updraft::base::Sha256::file(path, &size);

    if (!digest)
    {
        return wrong("--from-file: cannot read " + path);
    }

    m_fetch.sha256 = updraft::base::Crypto::toHex(*digest);
    m_fetch.size = size;
    return true;
}
