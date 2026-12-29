#include "SetupFile.h"

#include "updraft/base/Fs.h"

namespace updraft::installers
{

SetupFile::SetupFile(const std::string& path)
    : m_file(base::Fs::path(path), std::ios::binary | std::ios::ate)
{
    m_size = m_file ? std::int64_t(m_file.tellg()) : 0;
}

std::optional<std::string> SetupFile::read(std::int64_t at, std::size_t count)
{
    if (at < 0 || at > m_size || std::int64_t(count) > m_size - at)
    {
        return std::nullopt;
    }

    std::string out(count, '\0');

    m_file.clear();
    m_file.seekg(at);
    m_file.read(out.data(), std::streamsize(count));

    return m_file ? std::optional(out) : std::nullopt;
}

} // namespace updraft::installers
