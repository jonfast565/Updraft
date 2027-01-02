#include "updraft/agent_run/MachineFiles.h"

#include "updraft/files/Names.h"

#include <chrono>
#include <utility>

namespace updraft::agent
{

using files::FileBook;
using files::Operation;

namespace
{

constexpr std::chrono::milliseconds kTell{ 500 };
constexpr std::uint64_t kGib = std::uint64_t(1) << 30;

} // namespace

MachineFiles::MachineFiles(io::Scheduler& scheduler, Options options, Host host)
    : m_opt(std::move(options)),
      m_host(std::move(host)),
      m_disk(files::Disk::here(true)),
      m_reach(std::make_shared<const files::Reach>(*m_disk, m_opt.config.folders, m_opt.never)),
      m_timer(scheduler)
{
    const auto due = [this]
    {
        look();
    };

    m_timer.setCallback(due);
    m_timer.setRepeating(true);

    files::FileQueue::Options queue;
    queue.store = m_opt.store;
    queue.atOnce = m_opt.config.atOnce;

    queue.around = [this](const Operation& op)
    {
        const auto reach = files::Reach::of(op, *m_disk, m_opt.never, m_reach);
        return files::Task::Around
        {
            *m_disk,
            *reach,
            courierFor(op),
            std::uint64_t(m_opt.config.maxGib) * kGib,
            false,
            reach
        };
    };

    queue.changed = [this, &scheduler, alive = std::weak_ptr<int>(m_alive)]
    {
        const auto soon = [this, alive]
        {
            if (!alive.expired())
            {
                m_timer.start(kTell);
                look();
            }
        };

        scheduler.post(soon);
    };

    m_queue = std::make_unique<files::FileQueue>(*m_disk, std::move(queue));
    m_seen = m_queue->began(); // the history has the rest since last time

    if (!m_opt.config.change)
    {
        const auto changes = [](const Operation& op)
        {
            return op.changes();
        };

        take(changes, "switched off");
    }

    const auto elsewhere = [this](const Operation& op)
    {
        return !op.within.empty() && op.within != m_opt.buildFolder;
    };

    take(elsewhere, "the build folder is another one now");
    trustChanged();
}

MachineFiles::~MachineFiles()
{
    m_alive.reset();
    m_queue.reset();
}

void MachineFiles::carry(const std::string& account, std::shared_ptr<files::Courier> courier)
{
    const bool there = courier != nullptr;

    {
        const std::lock_guard lock(m_lock);

        m_account = account;
        m_courier = std::move(courier);
    }

    if (there)
    {
        m_queue->back(account);
    }

    m_queue->wake();
}

std::shared_ptr<files::Courier> MachineFiles::courierFor(const Operation& op) const
{
    const std::lock_guard lock(m_lock);

    if (!op.command.empty())
    {
        return m_jobs;
    }

    return op.account == m_account ? m_courier : nullptr;
}

void MachineFiles::carryJobs(std::shared_ptr<files::Courier> courier)
{
    const std::lock_guard lock(m_lock);

    m_jobs = std::move(courier);
}

// What ended goes into the history, once; the windows hear of everything.
void MachineFiles::look()
{
    const std::uint64_t now = m_queue->revision();
    if (now != m_seen)
    {
        for (const FileBook::Row& row : m_queue->rows(m_seen))
        {
            if (row.over() && row.revision > m_seen)
            {
                m_host.record(row.state == FileBook::State::Failed ? "warn" : "info", said(row));
            }
        }

        m_seen = now;
        m_host.changed();
    }

    if (!m_queue->busy())
    {
        m_timer.stop();
    }
}

std::string MachineFiles::said(const FileBook::Row& row)
{
    const Operation& op = row.op;
    std::string text = "files: " + op.by + ": " + Operation::name(op.kind) + " " + op.paths.front();

    if (op.paths.size() > 1)
    {
        text += " and " + std::to_string(op.paths.size() - 1) + " more";
    }

    if (!op.to.empty())
    {
        text += " to " + op.to;
    }

    if (row.state == FileBook::State::Failed)
    {
        return text + ": not done (" + row.code + (row.detail.empty() ? "" : ", " + row.detail) + ")";
    }

    return text + (row.state == FileBook::State::Removed ? ": stopped" : ": done");
}

void MachineFiles::take(const std::function<bool(const Operation&)>& gone, const std::string& why)
{
    for (const FileBook::Row& row : m_queue->rows())
    {
        if (!row.over() && gone(row.op) && m_queue->remove(row.op.number))
        {
            m_host.record("warn", "files: " + row.op.by + "'s operation " + std::to_string(row.op.number) +
                                      " is taken back: " + why);
        }
    }
}

void MachineFiles::trustChanged()
{
    const auto refused = [this](const Operation& op)
    {
        return !m_host.allowed(op);
    };

    take(refused, "no longer allowed");
}

} // namespace updraft::agent
