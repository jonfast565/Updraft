#include "updraft/legacy/ProgressFile.h"

#include "updraft/legacy/Files.h"

namespace updraft::legacy
{

ProgressFile::~ProgressFile()
{
    if (m_written)
    {
        m_host.remove(m_path);
    }
}

void ProgressFile::working(const std::string& what)
{
    if (m_bars.working(what))
    {
        write();
    }
}

void ProgressFile::progress(int percent)
{
    const bool first = m_bars.percent() < 0; // the window can stop guessing
    if (m_bars.progress(percent) && (first || m_host.uptimeSeconds() != m_when))
    {
        write();
    }
}

// An extra: where it cannot be written, the window shows that something is going on, but not how far it is.
void ProgressFile::write()
{
    std::string ignored;

    m_when = m_host.uptimeSeconds();
    m_written = Files::write(m_host, m_path, m_bars.ini(), &ignored) || m_written;
}

} // namespace updraft::legacy
