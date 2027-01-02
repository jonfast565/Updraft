#include "Asker.h"

#include "ClientLock.h"
#include "updraft/legacy/Files.h"

namespace updraft::win9x
{

bool Asker::wants(const std::function<bool()>& goesOn)
{
    const ClientLock lock(0);
    if (!lock || !Win9xHost::distrust(m_folder).empty())
    {
        return false;
    }

    m_cli.refresh();
    return m_watch.wants(goesOn);
}

void Asker::recall()
{
    constexpr std::uint64_t kMost = 64 * 1024;
    std::string why;
    if (const auto told = legacy::Files::read(m_host, file(), kMost, &why))
    {
        m_watch.goOnFrom(*told);
    }
}

void Asker::keep()
{
    std::string why;

    legacy::Files::write(m_host, file(), m_watch.told(), &why); // else the next one may check once too often
}

} // namespace updraft::win9x
