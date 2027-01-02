#include "updraft/legacy/FileWork.h"

#include "updraft/legacy/Files.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace updraft::legacy
{

using files::FileBook;
using files::Operation;
using RowState = FileBook::State;

FileWork::FileWork(Host& host, DiskCalls& calls, const Config::Files& config, std::string folder)
    : m_host(host),
      m_config(config),
      m_folder(std::move(folder)),
      m_kept(host, m_folder, "files"),
      m_disk(host, calls),
      m_reach(m_disk, spelled(m_disk, config.folders), { m_disk.names().path(m_folder) })
{
    const auto around = [this](const Operation& op)
    {
        constexpr std::uint64_t kGib = std::uint64_t(1) << 30;
        const auto reach = files::Reach::of(op, m_disk, { m_disk.names().path(m_folder) },
                                            std::shared_ptr<const files::Reach>(std::shared_ptr<void>(), &m_reach));
        return files::Task::Around
        {
            m_disk,
            *reach,
            courierFor(op),
            std::uint64_t(m_config.maxGib) * kGib,
            false,
            reach
        };
    };

    const auto clock = [this]
    {
        return m_host.now();
    };

    m_turn = std::make_unique<files::FileTurn>(around, clock);

    m_book.load(m_kept.load(), m_host.now()); // a damaged one is none: what it says was asked for isn't guessed at

    for (const std::string& half : m_book.sweep(m_host.now()))
    {
        m_disk.remove(half);
    }

    const auto fits = [this](const Operation& op)
    {
        return m_config.change || !op.changes();
    };

    trim(fits);
}

// The settings have them as the system writes them, the fleet in its own way.
std::vector<std::string> FileWork::spelled(const OldDisk& disk, const std::vector<std::string>& folders)
{
    std::vector<std::string> out;

    for (const std::string& folder : folders)
    {
        out.push_back(disk.names().path(folder));
    }

    return out;
}

void FileWork::trim(const Allowed& allowed)
{
    for (const FileBook::Row& row : rows())
    {
        if (!row.over() && !allowed(row.op))
        {
            remove(row.op.number);
        }
    }
}

std::shared_ptr<files::Courier> FileWork::courierFor(const Operation& op) const
{
    return !op.command.empty() ? m_jobs : op.account == m_account ? m_courier : nullptr;
}

void FileWork::carry(const std::string& account, std::shared_ptr<files::Courier> courier)
{
    m_account = account;
    m_courier = std::move(courier);

    if (m_courier)
    {
        m_book.back(account, m_host.now());
    }
}

void FileWork::carryJobs(std::shared_ptr<files::Courier> courier)
{
    m_jobs = std::move(courier);
}

void FileWork::opened(const std::string& by)
{
    m_by = by;
    m_endAsked = false;
    show();
}

std::uint64_t FileWork::add(Operation op)
{
    const std::uint64_t number = m_book.add(std::move(op), m_host.now());

    changed();
    return number;
}

bool FileWork::pause(std::uint64_t number)
{
    const bool done = m_book.pause(number, m_host.now());

    changed();
    return done;
}

bool FileWork::resume(std::uint64_t number)
{
    const bool done = m_book.resume(number, m_host.now());

    changed();
    return done;
}

bool FileWork::remove(std::uint64_t number)
{
    std::string half;
    const bool done = m_book.remove(number, m_host.now(), &half);

    if (!half.empty())
    {
        m_disk.remove(half);
    }

    changed();
    return done;
}

void FileWork::back(const std::string& account)
{
    m_book.back(account, m_host.now());
}

std::vector<FileBook::Row> FileWork::rows(std::uint64_t since) const
{
    std::vector<FileBook::Row> out;

    const auto isNews = [since](const FileBook::Row& row)
    {
        return row.revision > since;
    };

    std::ranges::copy_if(m_book.rows(), std::back_inserter(out), isNews);
    return out;
}

// What the window asked for, looked for once a second.
void FileWork::heed()
{
    const std::int64_t now = m_host.uptimeSeconds();

    if (now == m_heededAt)
    {
        return;
    }

    m_heededAt = now;

    for (const FileLine::Wished& one : FileLine::wishes(m_host, m_folder))
    {
        if (one.number == FileLine::kSession)
        {
            m_endAsked = m_endAsked || (one.wish == FileLine::Wish::Stop && !m_by.empty());
            continue;
        }

        one.wish == FileLine::Wish::Stop    ? remove(one.number)
        : one.wish == FileLine::Wish::Pause ? pause(one.number)
                                            : resume(one.number);
    }
}

FileWork::Did FileWork::step()
{
    heed();

    if (!m_runs)
    {
        m_runs = m_turn->pick(&m_book, false);

        if (!m_runs)
        {
            return Did::Nothing;
        }

        for (const FileBook::Row& row : m_book.rows())
        {
            m_running = row.state == RowState::Running ? row.op.number : m_running;
        }
    }

    m_turn->work();
    m_runs = m_turn->settle(&m_book);
    bar();

    if (!m_runs)
    {
        changed();
        return Did::Worked;
    }

    const std::int64_t now = m_host.uptimeSeconds();

    if (now != m_shownAt)
    {
        show();
    }

    if (now - m_keptAt >= kKeep)
    {
        keep();
    }

    return m_turn->idle() ? Did::Waited : Did::Worked;
}

void FileWork::bar()
{
    const FileBook::Row* row = m_book.find(m_running);

    if (!row)
    {
        return;
    }

    const FileLine line = FileLine::of(*row);

    m_host.working(line.text);

    if (line.percent >= 0)
    {
        m_host.progress(line.percent);
    }
}

void FileWork::changed()
{
    keep();
    show();
}

void FileWork::keep()
{
    m_keptAt = m_host.uptimeSeconds();
    m_kept.save(m_book.toJson());
}

// An extra: where it can't be written, the bar still says what goes on.
void FileWork::show()
{
    std::vector<FileLine> all;
    std::string ignored;

    for (const FileBook::Row& row : m_book.rows())
    {
        all.push_back(FileLine::of(row));
    }

    const auto isOver = [](const FileLine& one)
    {
        return !one.over;
    };

    std::ranges::reverse(all); // of what is over the latest first

    const auto over = std::ranges::stable_partition(all, isOver).begin();

    std::reverse(all.begin(), over); // and what comes next in its order

    if (!m_by.empty())
    {
        all.insert(all.begin(), FileLine::session(m_by));
    }

    m_shownAt = m_host.uptimeSeconds();
    Files::write(m_host, fileOf(FileLine::kList), FileLine::ini(all), &ignored);
}

void FileWork::rest()
{
    if (m_runs)
    {
        m_book.pause(m_running, m_host.now());
        m_turn->settle(&m_book); // it hears of it
        m_turn->work();
        m_runs = m_turn->settle(&m_book);
        m_book.resume(m_running, m_host.now());
    }

    changed();
}

} // namespace updraft::legacy
