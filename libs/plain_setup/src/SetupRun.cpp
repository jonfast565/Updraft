#include "updraft/plain_setup/SetupRun.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <memory>
#include <set>

namespace updraft::plain_setup
{

using base::Text;
using base::Version;

namespace
{

constexpr int kChecked = 20; // percent
constexpr int kWritten = 90;
constexpr const char* kStopped = "cancelled";

}

std::optional<SetupList> SetupRun::present(const std::string& folder) const
{
    const auto text = m_disk.read(m_disk.join(folder, std::string(SetupList::kFile)), SetupList::kLongest);
    std::string why;

    return text ? SetupList::read(*text, &why) : std::nullopt;
}

std::string SetupRun::refusal(const SetupList& list, const std::string& folder) const
{
    constexpr std::size_t kLongestPath = 250; // of 259, with room for the work folder
    constexpr std::int64_t kRoom = 4 * 1024 * 1024;

    if (const auto before = present(folder))
    {
        if (before->id != list.id)
        {
            return before->name + " is in this folder. Choose another.";
        }

        if (*Version::parse(list.version) < *Version::parse(before->version))
        {
            return "A newer version is installed already: " + before->version;
        }
    }

    for (const SetupList::File& file : list.files)
    {
        const std::string whole = m_disk.join(folder, std::string(SetupList::kWork) + "/new/" + file.path);
        if (Text::utf16Length(whole) > kLongestPath)
        {
            return "This path is too long for its files.";
        }
    }

    const std::int64_t free = m_disk.freeBytes(folder);

    return free >= 0 && free < list.total() + kRoom ? "There is not enough space on this disk." : "";
}

std::string SetupRun::write(FolderSwap* swap, const SetupPayload& payload, SetupSource& source)
{
    const std::vector<SetupList::File>& files = payload.list().files;
    const std::int64_t all = std::max<std::int64_t>(payload.list().total(), 1);
    std::unique_ptr<SetupDisk::Output> output;
    std::string at;
    std::size_t next = 0;
    std::int64_t left = 0;
    std::int64_t done = 0;

    // Opens the next file, and makes the empty ones and the folders before it. "" also when there is none
    const auto advance = [&]() -> std::string
    {
        while (left == 0)
        {
            if (output && !output->close())
            {
                return "Can't write " + at;
            }

            output.reset();

            if (next == files.size())
            {
                return {};
            }

            const SetupList::File& file = files[next++];

            if (file.isFolder)
            {
                continue;
            }

            if (std::string why = swap->fresh(file.path, &at); !why.empty())
            {
                return why;
            }

            output = m_disk.create(at);

            if (!output)
            {
                return "Can't write " + at;
            }

            left = file.size;
        }

        return {};
    };

    std::string why = advance();

    const auto take = [&](std::string_view part) -> std::string
    {
        while (!part.empty())
        {
            if (!output)
            {
                return "This file is damaged. Download it again.";
            }

            const auto count = std::size_t(std::min<std::int64_t>(left, std::int64_t(part.size())));

            if (!output->write(part.substr(0, count)))
            {
                return "Can't write " + at;
            }

            part.remove_prefix(count);
            left -= std::int64_t(count);
            done += std::int64_t(count);

            if (std::string stopped = advance(); !stopped.empty())
            {
                return stopped;
            }
        }

        return m_progress(kChecked + int(done * (kWritten - kChecked) / all)) ? "" : kStopped;
    };

    if (why.empty())
    {
        why = payload.unpack(source, take);
    }

    return why.empty() && (output || next != files.size()) ? "This file is damaged. Download it again." : why;
}

std::string SetupRun::writeOwn(FolderSwap* swap, const SetupPayload& payload, SetupSource& source)
{
    constexpr std::size_t kBlock = 64 * 1024;
    std::string at;
    std::string why = swap->fresh(std::string(SetupList::kFile), &at);

    auto list = why.empty() ? m_disk.create(at) : nullptr;
    if (!list || !list->write(payload.list().text()) || !list->close())
    {
        return why.empty() ? "Can't write " + at : why;
    }

    why = swap->fresh(std::string(SetupList::kRemover), &at);

    auto program = why.empty() ? m_disk.create(at) : nullptr;

    for (std::int64_t done = 0; program && done < payload.programSize(); done += std::int64_t(kBlock))
    {
        const auto count = std::size_t(std::min<std::int64_t>(kBlock, payload.programSize() - done));
        const auto part = source.read(done, count);
        if (!part || !program->write(*part))
        {
            return "Can't write " + at;
        }
    }

    return program && program->close() ? "" : "Can't write " + at;
}

std::string SetupRun::exchange(FolderSwap* swap, const std::optional<SetupList>& before, const SetupList* after)
{
    std::set<std::string> old{ std::string(SetupList::kFile), std::string(SetupList::kRemover) };
    std::vector<std::string> fresh;

    for (const SetupList* list : { before ? &*before : nullptr, after })
    {
        for (const SetupList::File& file : list ? list->files : std::vector<SetupList::File>())
        {
            if (!file.isFolder)
            {
                old.insert(file.path);
            }
        }
    }

    for (const std::string& path : old)
    {
        if (std::string why = swap->take(path); !why.empty())
        {
            return why;
        }
    }

    for (const SetupList::File& file : after ? after->files : std::vector<SetupList::File>())
    {
        if (std::string why = file.isFolder ? swap->makeFolder(file.path) : swap->put(file.path); !why.empty())
        {
            return why;
        }
    }

    // The list comes last: with it, the folder is an installed product
    for (const std::string_view own : { SetupList::kRemover, SetupList::kFile })
    {
        if (std::string why = after ? swap->put(std::string(own)) : std::string(); !why.empty())
        {
            return why;
        }
    }

    return {};
}

std::string SetupRun::tell(const std::optional<SetupList>& before, const SetupList& after, const std::string& folder)
{
    if (before)
    {
        m_ground.leave(*before, folder);
    }

    std::string why = m_ground.enter(after, folder);

    if (!why.empty())
    {
        m_ground.leave(after, folder);

        if (before)
        {
            m_ground.enter(*before, folder);
        }
    }

    return why;
}

std::vector<std::string> SetupRun::foldersOf(const SetupList& list)
{
    std::set<std::string> all;

    for (const SetupList::File& file : list.files)
    {
        std::string path = file.isFolder ? file.path + "/" : file.path;
        for (std::size_t slash = path.rfind('/'); slash != std::string::npos; slash = path.rfind('/'))
        {
            path.resize(slash);
            all.insert(path);
        }
    }

    return { all.rbegin(), all.rend() }; // a folder sorts before what is in it
}

// Only empty ones go: people may have put something there.
void SetupRun::removeFolders(const SetupList& before, const SetupList* after, const std::string& folder)
{
    const std::vector<std::string> kept = after ? foldersOf(*after) : std::vector<std::string>();
    for (const std::string& path : foldersOf(before))
    {
        if (std::ranges::find(kept, path) == kept.end())
        {
            m_disk.removeFolder(m_disk.join(folder, path));
        }
    }

    if (!after)
    {
        m_disk.removeFolder(folder);
    }
}

SetupRun::End SetupRun::failed(FolderSwap* swap, const std::string& why)
{
    swap->undo();
    m_why = why;
    return why == kStopped ? End::Cancelled : End::Failed;
}

SetupRun::End SetupRun::install(const SetupPayload& payload, SetupSource& source, const std::string& folder)
{
    const SetupList& list = payload.list();

    const auto checked = [this](std::int64_t done, std::int64_t of)
    {
        return m_progress(int(done * kChecked / of));
    };

    m_why = refusal(list, folder);

    if (m_why.empty())
    {
        m_why = payload.check(source, checked);
    }

    if (!m_why.empty())
    {
        return m_why == kStopped ? End::Cancelled : End::Failed;
    }

    FolderSwap swap(m_disk, folder);
    std::string why = swap.open();

    // Read after open(), which may have brought it back
    const auto before = present(folder);

    if (why.empty())
    {
        why = write(&swap, payload, source);
    }

    if (why.empty())
    {
        why = writeOwn(&swap, payload, source);
    }

    if (why.empty())
    {
        why = exchange(&swap, before, &list);
    }

    if (why.empty())
    {
        why = tell(before, list, folder);
    }

    if (!why.empty())
    {
        return failed(&swap, why);
    }

    const bool isWhole = swap.commit();

    if (before)
    {
        removeFolders(*before, &list, folder);
    }

    m_progress(100);
    return isWhole ? End::Done : End::Restart;
}

SetupRun::End SetupRun::remove(const std::string& folder)
{
    FolderSwap swap(m_disk, folder);
    std::string why = swap.open();
    const auto before = present(folder);

    if (why.empty() && !before)
    {
        why = "The list of its files is missing or damaged.";
    }

    if (why.empty())
    {
        why = exchange(&swap, before, nullptr);
    }

    if (!why.empty())
    {
        return failed(&swap, why);
    }

    m_ground.leave(*before, folder);

    const bool isWhole = swap.commit();

    removeFolders(*before, nullptr, folder);
    m_progress(100);
    return isWhole ? End::Done : End::Restart;
}

} // namespace updraft::plain_setup
