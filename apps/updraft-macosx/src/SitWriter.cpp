#include "SitWriter.h"

#include "updraft/legacy/Charset.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ctime>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace updraft::macosx
{

using legacy::StuffIt;

namespace
{

class OpenFile : public legacy::Stream
{
public:
    explicit OpenFile(int fd)
        : m_fd(fd)
    {}

    ~OpenFile() override
    {
        if (m_fd >= 0)
        {
            close(m_fd);
        }
    }

    std::ptrdiff_t read(char* to, std::size_t max) override { return ::read(m_fd, to, max); }

    bool write(const char* from, std::size_t count) override
    {
        while (count > 0)
        {
            const ssize_t n = ::write(m_fd, from, count);

            if (n <= 0)
            {
                return false;
            }

            from += n;
            count -= std::size_t(n);
        }

        return true;
    }

    bool finish() override
    {
        const int fd = m_fd;
        m_fd = -1;
        return close(fd) == 0;
    }

private:
    int m_fd;
};

} // namespace

// The Finder shows a ":" in a file's name as "/", and an archive's names have it that way.
std::string SitWriter::pathOf(const StuffIt::Entry& entry) const
{
    std::string path = m_folder;

    for (std::string name : entry.path)
    {
        std::replace(name.begin(), name.end(), '/', ':');
        path += "/" + legacy::Charset::toUtf8(name, legacy::Charset::Name::MacRoman);
    }

    return path;
}

std::string SitWriter::begin(const StuffIt::Entry& entry)
{
    const std::string path = pathOf(entry);

    if (entry.folder)
    {
        return mkdir(path.c_str(), 0755) == 0 && describe(path, entry) ? std::string()
                                                                       : "Cannot write " + entry.path.back();
    }

    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644); // never over something, never through a link

    if (fd < 0)
    {
        return "Cannot write " + entry.path.back();
    }

    close(fd);
    return {};
}

std::unique_ptr<legacy::Stream> SitWriter::fork(const StuffIt::Entry& entry, StuffIt::Fork which)
{
    const std::string path = pathOf(entry) + (which == StuffIt::Fork::Resource ? "/..namedfork/rsrc" : "");
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT, 0644);
    return fd < 0 ? nullptr : std::make_unique<OpenFile>(fd);
}

std::string SitWriter::end(const StuffIt::Entry& entry)
{
    const std::string path = pathOf(entry);

    if (!describe(path, entry) || (isProgram(path) && chmod(path.c_str(), 0755) != 0))
    {
        return "Cannot write " + entry.path.back();
    }

    if (entry.modified == 0)
    {
        return {};
    }

    constexpr std::int64_t k1904 = 2082844800; // seconds to 1970
    const std::time_t shown = std::time_t(std::int64_t(entry.modified) - k1904);
    std::tm local = *gmtime(&shown); // the archive has the time as a clock on the wall showed it
    local.tm_isdst = -1;
    const timeval when = { std::mktime(&local), 0 }, both[] = { when, when };
    utimes(path.c_str(), both); // a wrong date is no reason to stop
    return {};
}

bool SitWriter::describe(const std::string& path, const StuffIt::Entry& entry)
{
    constexpr std::uint32_t kOnDesk = 0x0001, kPlaced = 0x0100; // only true where it came from
    unsigned char info[32] = {};
    const auto put = [&info](std::size_t at, std::uint32_t v, int bytes)
    {
        for (int i = 0; i < bytes; ++i)
        {
            info[at + std::size_t(i)] = static_cast<unsigned char>(v >> 8 * (bytes - 1 - i));
        }
    };

    put(0, entry.type, 4);
    put(4, entry.creator, 4);
    put(8, entry.finderFlags & ~(kOnDesk | kPlaced), 2);
    const unsigned char none[32] = {};
    return std::memcmp(info, none, sizeof info) == 0 ||
           setxattr(path.c_str(), "com.apple.FinderInfo", info, sizeof info, 0, XATTR_NOFOLLOW) == 0;
}

// An archive does not say which files may run, so their first bytes do: Mach-O for one or more processors, PEF, a script.
bool SitWriter::isProgram(const std::string& path)
{
    unsigned char s[4] = {};
    const int fd = open(path.c_str(), O_RDONLY);
    const bool read = fd >= 0 && ::read(fd, s, sizeof s) == ssize_t(sizeof s);

    if (fd >= 0)
    {
        close(fd);
    }

    const std::uint32_t v = std::uint32_t(s[0]) << 24 | std::uint32_t(s[1]) << 16 | std::uint32_t(s[2]) << 8 | s[3];
    static const std::uint32_t kStarts[] = { 0xfeedface, 0xfeedfacf, 0xcefaedfe, 0xcffaedfe, 0xcafebabe, 0x4a6f7921 };
    return read &&
           ((s[0] == '#' && s[1] == '!') || std::find(std::begin(kStarts), std::end(kStarts), v) != std::end(kStarts));
}

} // namespace updraft::macosx
