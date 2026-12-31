#include "WindowsSource.h"

#include "../AtomicFile.h"
#include "updraft/base/Fs.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/uds/Files.h"

namespace updraft::uds
{

WindowsSource::WindowsSource(const std::string& path)
    : m_in(base::Fs::path(path), std::ios::binary)
{
    if (!m_in)
    {
        fail(AtomicFile::errnoText());
    }
}

std::ptrdiff_t WindowsSource::read(char* to, std::size_t size)
{
    m_in.read(to, std::streamsize(size));
    return m_in.bad() ? -1 : std::ptrdiff_t(m_in.gcount());
}

std::string WindowsSource::doubted(const std::string& path) const
{
    std::string why;

    return base::TrustedPath::isTrusted(Files::folderOf(path), &why) && base::TrustedPath::isTrusted(path, &why)
               ? std::string()
               : why;
}

} // namespace updraft::uds
