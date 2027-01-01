#include "updraft/legacy/KeptFile.h"

#include "updraft/legacy/Files.h"

namespace updraft::legacy
{

using base::Json;

// The new one is only there when the computer went off between the two steps of save(): it was complete by then.
Json KeptFile::load() const
{
    for (const char* ending : { ".jsn", ".new" })
    {
        std::string why;
        const auto text = Files::read(m_host, path(ending), kMost, &why);

        if (auto json = text ? Json::parse(*text) : std::nullopt)
        {
            return std::move(*json);
        }
    }

    return {};
}

bool KeptFile::save(const Json& json) const
{
    std::string why;

    m_host.remove(path(".new")); // one from before may be open to others

    if (!Files::writePrivate(m_host, path(".new"), json.dump(), &why))
    {
        return false;
    }

    m_host.remove(path(".jsn"));
    return m_host.rename(path(".new"), path(".jsn"));
}

} // namespace updraft::legacy
