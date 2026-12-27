#include "MacApplication.h"

#include "MacFile.h"
#include "MacSystem.h"
#include "updraft/legacy/MacBinary.h"

#include <algorithm>
#include <memory>
#include <vector>

#include <Processes.h>

namespace updraft::macos9
{

namespace
{

// Reads a file from front to back, keeping count.
class Forward
{
public:
    explicit Forward(std::unique_ptr<legacy::Stream> in)
        : m_in(std::move(in)),
          m_block(32 * 1024)
    {}

    // The next `count` bytes to `out`, or past them when it is null.
    bool pass(std::int64_t count, legacy::Stream* out)
    {
        while (count > 0)
        {
            const std::ptrdiff_t n =
                m_in->read(m_block.data(), std::size_t(std::min<std::int64_t>(count, std::int64_t(m_block.size()))));

            if (n <= 0 || (out && !out->write(m_block.data(), std::size_t(n))))
            {
                return false;
            }

            count -= n;
            m_at += n;
        }

        return true;
    }

    bool part(std::uint32_t at, std::uint32_t size, legacy::Stream* out)
    {
        return out && pass(std::int64_t(at) - m_at, nullptr) && pass(size, out) && out->finish();
    }

    std::string first(std::size_t count)
    {
        std::string s(count, '\0');
        const std::ptrdiff_t n = m_in ? m_in->read(s.data(), count) : -1;
        s.resize(std::size_t(std::max<std::ptrdiff_t>(n, 0)));
        m_at = std::int64_t(s.size());
        return s;
    }

private:
    std::unique_ptr<legacy::Stream> m_in;
    std::vector<char> m_block;
    std::int64_t m_at = 0;
};

} // namespace

std::string MacApplication::unpack(const std::string& from, const FSSpec& where, bool applicationOnly)
{
    FSSpec source, to = where;

    if (MacFile::spec(from, &source) != noErr)
    {
        return "The installer is gone";
    }

    Forward in(MacFile::open(source, MacFile::Fork::Data, false));
    std::string why;
    const auto file = legacy::MacBinary::parse(in.first(legacy::MacBinary::kHeader), MacFile::dataSize(source), &why);

    if (!file)
    {
        return why;
    }

    if (applicationOnly && file->type != 'APPL')
    {
        return "Not an application";
    }

    if (Hfs::create(to, file->creator, file->type) != noErr)
    {
        return "Cannot write the installer (is the disk full?)";
    }

    if (file->hasIcons)
    {
        constexpr unsigned short kHasBundle = 0x2000;
        FInfo info = {};
        if (Hfs::about(to, &info) == noErr)
        {
            info.fdFlags |= kHasBundle;
            Hfs::set(to, info);
        }
    }

    const bool data = in.part(file->dataAt, file->dataSize, MacFile::open(to, MacFile::Fork::Data, true).get());
    if (data && in.part(file->resourceAt, file->resourceSize, MacFile::open(to, MacFile::Fork::Resource, true).get()))
    {
        return {};
    }

    Hfs::remove(to);
    return "Cannot write the installer (is the disk full?)";
}

legacy::RunResult MacApplication::open(const legacy::RunRequest& request)
{
    legacy::RunResult result;
    FSSpec spec;
    const OSErr there = MacFile::spec(request.folder + ":Installer", &spec);

    if (there == noErr && Hfs::remove(spec) != noErr)
    {
        result.error = "The last installer is still open";
        return result;
    }

    if (there != noErr && there != fnfErr)
    {
        result.error = "Cannot open " + request.folder;
        return result;
    }

    result.error = unpack(request.file, spec, true);

    if (!result.error.empty())
    {
        return result;
    }

    return start(spec);
}

legacy::RunResult MacApplication::start(FSSpec spec)
{
    legacy::RunResult result;

    if (MacSystem::before7())
    {
        result.error = "System 6 cannot open an application for Updraft: publish it as an archive (.sit)";
        return result;
    }

    constexpr LaunchFlags kNoFileFlags = 0x0800; // use the application's own
    LaunchParamBlockRec launch = {};
    launch.launchBlockID = extendedBlock;
    launch.launchEPBLength = extendedBlockLen;
    launch.launchControlFlags = launchContinue | kNoFileFlags;
    launch.launchAppSpec = &spec;

    const OSErr e = LaunchApplication(&launch);
    if (e == noErr)
    {
        result.end = legacy::RunResult::End::Unknown;
    }
    else
    {
        result.error = e == memFullErr ? "Not enough memory: quit other applications"
                                       : "Mac OS could not open it (error " + std::to_string(e) + ")";
    }

    return result;
}

} // namespace updraft::macos9
