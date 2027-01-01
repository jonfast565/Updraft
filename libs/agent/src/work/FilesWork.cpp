#include "FilesWork.h"

#include "updraft/base/Text.h"
#include "updraft/files/Listed.h"
#include "updraft/files/Names.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using files::FileBook;
using State = FileBook::State;

std::uint64_t FilesWork::number(const WorkRef& work) const
{
    const std::string_view text = work.command;

    std::uint64_t one = 0;

    for (const FileBook::Row& row : m_files && !work.job ? m_files->rows() : std::vector<FileBook::Row>{})
    {
        if (!text.empty() && row.op.command == text && !row.over())
        {
            return row.op.number;
        }
    }

    return !work.job && text.starts_with(MachineFiles::kWork) &&
                   base::Text::toUInt64(text.substr(MachineFiles::kWork.size()), &one)
               ? one
               : 0;
}

bool FilesWork::holds(const WorkRef& work) const
{
    const std::uint64_t one = number(work);

    if (!m_files || one == 0)
    {
        return false;
    }

    const auto matches = [one](const FileBook::Row& row)
    {
        return row.op.number == one && !row.over();
    };

    return std::ranges::any_of(m_files->rows(), matches);
}

WorkAnswer FilesWork::stop(const WorkRef& work)
{
    return m_files->desk().remove(number(work)) ? WorkAnswer{} : WorkAnswer{ "no-job" };
}

WorkAnswer FilesWork::pause(const WorkRef& work)
{
    return m_files->desk().pause(number(work)) ? WorkAnswer{} : WorkAnswer{ "already-paused" };
}

WorkAnswer FilesWork::resume(const WorkRef& work)
{
    return m_files->desk().resume(number(work)) ? WorkAnswer{} : WorkAnswer{ "not-paused" };
}

// Names without their folders: everybody who may use this computer sees them.
base::Json FilesWork::shown(const FileBook::Row& row)
{
    const files::Listed one = files::Listed::of(row, {});
    const bool paused = row.state == State::Paused;
    const bool bytes = one.progress.ofBytes > 0;

    return entry(std::string(MachineFiles::kWork) + std::to_string(one.number), "files", paused,
                 row.state == State::Running ? "running" : "queued", true)
        .set("action", files::Operation::name(one.kind))
        .set("name", files::Names::last(one.path))
        .set("more", std::int64_t(one.paths) - 1)
        .set("by", one.by)
        .set("away", row.state == State::Away)
        .set("progress", one.thousandths() / 1000.0)
        .set("bytes", std::int64_t(bytes ? one.progress.bytes : 0))
        .set("total", std::int64_t(one.progress.ofBytes))
        .set("items", std::int64_t(one.progress.items))
        .set("of_items", std::int64_t(one.progress.ofItems))
        .set("speed", std::int64_t(one.speed))
        .set("remaining", one.secondsLeft());
}

// Those that run first: of a thousand that wait, a window needs only the next ones.
void FilesWork::list(base::Json* all) const
{
    if (!m_files)
    {
        return;
    }

    std::vector<FileBook::Row> rows = m_files->rows();

    const auto over = [](const FileBook::Row& row)
    {
        return row.over();
    };

    const auto runs = [](const FileBook::Row& row)
    {
        return row.state == State::Running;
    };

    std::erase_if(rows, over);
    std::ranges::stable_partition(rows, runs);
    rows.resize(std::min(rows.size(), kListed));

    for (const FileBook::Row& row : rows)
    {
        all->push(shown(row));
    }
}

} // namespace updraft::agent
