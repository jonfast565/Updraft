#include "SitMaker.h"

#include "Archive.h"

#include "updraft/base/Fs.h"
#include "updraft/base/LocalTime.h"
#include "updraft/installers/PackedFile.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <limits>

#ifdef __APPLE__
#include <sys/xattr.h>
#endif

namespace updraft::packager
{

using base::Fs;
using legacy::StuffItWriter;
namespace fs = std::filesystem;

namespace
{

constexpr std::uint32_t kSeconds1904To1970 = 2082844800u;
constexpr int kReads = 2; // of each file: once for its check sum

}

std::string SitMaker::write(const Finding& found, const std::string& name, const std::string& file)
{
    const bool isFolder = found.in(Finding::Kind::Folder);
    const fs::path from = Fs::path(found.path);
    Item item;

    if (std::string why = take(from, isFolder ? name : Fs::utf8(from.filename()), &item); !why.empty())
    {
        return why;
    }

    std::ofstream out(Fs::path(file), std::ios::binary | std::ios::trunc);

    const auto keep = [&](std::string_view part)
    {
        out.write(part.data(), std::streamsize(part.size()));
        return bool(out) && !m_job.stopped();
    };

    std::string why = StuffItWriter(keep).write({ item });

    out.close();

    if (m_job.stopped())
    {
        return "cancelled";
    }

    return out ? why : "cannot write " + file;
}

std::string SitMaker::take(const fs::path& from, const std::string& name, Item* item)
{
    std::error_code ec;

    item->name = name;

    // On the disk a slash in a Mac's name is a colon
    std::ranges::replace(item->name, ':', '/');

    if (fs::is_symlink(from, ec))
    {
        return "it holds a link, which an old Mac doesn't know: " + name;
    }

    item->modified = dateOf(from);
    takeFinderInfo(from.string(), item);
    return fs::is_directory(from, ec) ? takeFolder(from, item) : takeFile(from, item);
}

// An old Mac's clock shows the time of the place it is at.
std::uint32_t SitMaker::dateOf(const fs::path& path)
{
    using namespace std::chrono;

    std::error_code ec;
    const auto when = fs::last_write_time(path, ec);

    if (ec)
    {
        return 0;
    }

    const auto age = duration_cast<seconds>(fs::file_time_type::clock::now() - when);
    const auto local = base::LocalTime::fromUtc(time_point_cast<milliseconds>(system_clock::now() - age));
    const auto day = sys_days(year(local.year) / local.month / local.day);
    const auto since1970 = seconds(day.time_since_epoch()) + minutes(local.minuteOfDay()) + seconds(local.second);

    return std::uint32_t(since1970.count() + kSeconds1904To1970);
}

std::string SitMaker::takeFolder(const fs::path& from, Item* item)
{
    std::vector<fs::path> inside;
    std::error_code ec;

    item->folder = true;

    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!Archive::isLitter(Fs::utf8(it->path().filename())))
        {
            inside.push_back(it->path());
        }
    }

    if (ec || m_job.stopped())
    {
        return ec ? "it cannot be read: " + ec.message() : "cancelled";
    }

    std::ranges::sort(inside);

    for (const fs::path& path : inside)
    {
        if (std::string why = take(path, Fs::utf8(path.filename()), &item->items.emplace_back()); !why.empty())
        {
            return why;
        }
    }

    return {};
}

std::string SitMaker::takeFile(const fs::path& from, Item* item)
{
    std::error_code ec;
    const std::uint64_t size = fs::file_size(from, ec);

    if (ec || size > std::uint64_t(std::numeric_limits<std::int32_t>::max()))
    {
        return ec ? "cannot read " + item->name + ": " + ec.message()
                  : item->name + " is larger than 2 GB, more than an old Mac can open";
    }

    item->data = forkOf(Fs::utf8(from), size);

#ifdef __APPLE__
    const std::string resources = Fs::utf8(from) + "/..namedfork/rsrc";
    const ssize_t length = getxattr(from.c_str(), XATTR_RESOURCEFORK_NAME, nullptr, 0, 0, XATTR_NOFOLLOW);
    if (length > 0)
    {
        item->resource = forkOf(resources, std::uint64_t(length));
    }
#endif

    return {};
}

StuffItWriter::Fork SitMaker::forkOf(const std::string& file, std::uint64_t size)
{
    StuffItWriter::Fork fork;

    m_total += kReads * std::int64_t(size);
    fork.size = std::uint32_t(size);

    fork.read = [this, file](const StuffItWriter::Sink& sink)
    {
        const auto pass = [&](std::string_view part)
        {
            m_done += std::int64_t(part.size());

            if (m_job.progress)
            {
                m_job.progress(m_done, m_total);
            }

            return !m_job.stopped() && sink(part);
        };

        return installers::PackedFile::readFile(file, pass);
    };

    return fork;
}

void SitMaker::takeFinderInfo(const std::string& file, Item* item)
{
#ifdef __APPLE__
    constexpr std::size_t kInfo = 32;
    constexpr std::uint16_t kKept = 0x6000 | 0x0400 | 0x1000; // a bundle, invisible, with its own icon, a locked name
    unsigned char info[kInfo] = {};

    if (getxattr(file.c_str(), XATTR_FINDERINFO_NAME, info, kInfo, 0, XATTR_NOFOLLOW) != ssize_t(kInfo))
    {
        return;
    }

    const auto number = [&info](std::size_t at, int bytes)
    {
        std::uint32_t value = 0;

        for (int i = 0; i < bytes; ++i)
        {
            value = value << 8 | info[at + std::size_t(i)];
        }

        return value;
    };

    item->finderFlags = std::uint16_t(number(8, 2) & kKept);

    if (number(0, 4) != 0)
    {
        item->type = number(0, 4);
        item->creator = number(4, 4);
    }
#else
    (void)file;
    (void)item;
#endif
}

} // namespace updraft::packager
