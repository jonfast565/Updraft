#include "updraft/agent_run/FileJobs.h"

#include "updraft/base/Crypto.h"
#include "updraft/files/MutexLatch.h"
#include "updraft/files/Parcel.h"
#include "updraft/files/ParcelIn.h"
#include "updraft/fleet/BuildFolder.h"
#include "updraft/model/SealedLetter.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using base::Crypto;
using base::Json;
using base::Time;
using files::FileBook;
using State = FileBook::State;

void FileJobs::begin()
{
    load();
    makeSpares();

    const auto due = [this]
    {
        again();
    };

    m_timer.setCallback(due);
    m_timer.setRepeating(true);
    m_timer.start(kAgain);
    m_files.carryJobs(shared_from_this());
    again();
    look();
}

std::string FileJobs::add(const fleet::Command& c, const std::string& by, const Trust& trust)
{
    std::string within;

    if (std::string why = fleet::BuildFolder::refusal(trust, c, m_files.buildFolder(), &within); !why.empty())
    {
        return why;
    }

    {
        const std::lock_guard lock(m_lock); // until it is known here, nobody gets a courier for it

        const std::uint64_t number = m_files.desk().add(fleet::FileJobBook::operation(c, by, within));

        if (number == 0)
        {
            return "busy";
        }

        m_jobs.add(c, number);
    }

    makeSpares();
    keep();
    m_files.desk().back(c.account); // it may have looked for its courier too early
    return {};
}

bool FileJobs::waits(const std::string& command) const
{
    const auto matches = [&](const FileBook::Row& row)
    {
        return row.op.command == command && row.state == State::Waiting;
    };

    return std::ranges::any_of(m_files.rows(), matches);
}

void FileJobs::look()
{
    std::vector<fleet::FileJobBook::Ended> over;

    {
        const std::lock_guard lock(m_lock);

        over = m_jobs.over(m_files.rows());
    }

    if (!over.empty())
    {
        keep();
    }

    for (const auto& one : over)
    {
        m_host.ended(one.command, one.outcome, one.code);
    }
}

void FileJobs::again()
{
    for (const FileBook::Row& row : m_files.rows())
    {
        if (row.op.command.empty() || row.state != State::Away)
        {
            continue;
        }

        bool late = true;

        {
            const std::lock_guard lock(m_lock);

            late = m_jobs.late(row.op.command, Time::now());
        }

        late ? m_files.desk().remove(row.op.number) : m_files.desk().resume(row.op.number);
    }
}

std::shared_ptr<files::Courier::Incoming> FileJobs::incoming(const files::Operation& operation)
{
    const std::lock_guard lock(m_lock);
    auto* const job = m_jobs.find(operation.command);

    if (!job)
    {
        return nullptr;
    }

    const auto wake = [&files = m_files]
    {
        files.wake();
    };

    return std::make_shared<files::ParcelIn>(files::ParcelIn::From
    {
        std::make_shared<files::MutexLatch>(),
        m_host.shelf(operation.command),
        job->key,
        job->size,
        wake
    });
}

std::shared_ptr<files::Courier::Outgoing> FileJobs::outgoing(const files::Operation& operation)
{
    {
        const std::lock_guard lock(m_lock);

        auto* const job = m_jobs.find(operation.command);
        if (!job || job->spare.letter.empty())
        {
            return nullptr;
        }
    }

    const auto locked = [weak = weak_from_this(), command = operation.command](const std::string& list)
    {
        const auto self = weak.lock();

        return self ? self->lockFor(command, list) : files::ParcelOut::Lock{};
    };

    const auto wake = [&files = m_files]
    {
        files.wake();
    };

    return std::make_shared<files::ParcelOut>(
        files::ParcelOut::To
        {
            std::make_shared<files::MutexLatch>(),
            m_host.shelf(operation.command),
            locked,
            wake
        });
}

// The same files go on with the same key and letter; others get new ones.
files::ParcelOut::Lock FileJobs::lockFor(const std::string& command, const std::string& list)
{
    const std::string hash = Crypto::sha256Hex(list);
    const std::lock_guard lock(m_lock);
    auto* const job = m_jobs.find(command);

    if (!job)
    {
        return {};
    }

    if (job->list != hash)
    {
        job->lock = std::exchange(job->spare, {});
        job->list = hash;

        const auto soon = [weak = weak_from_this()]
        {
            if (const auto self = weak.lock())
            {
                self->makeSpares();
                self->keep();
            }
        };

        m_scheduler.post(soon);
    }

    return job->lock;
}

void FileJobs::makeSpares()
{
    const std::lock_guard lock(m_lock);

    for (auto& [command, job] : m_jobs.all())
    {
        if (job.readers.empty() || !job.spare.letter.empty())
        {
            continue;
        }

        job.spare = fleet::FileJobBook::locked(command, m_host.machine, Crypto::randomBytes(files::Parcel::kKey),
                                               job.readers, m_host.sign, SealedLetter::random());
    }
}

void FileJobs::keep() const
{
    std::string all;

    {
        const std::lock_guard lock(m_lock);

        all = m_jobs.toJson().dump();
    }

    m_host.keep(all);
}

void FileJobs::load()
{
    const std::lock_guard lock(m_lock);

    m_jobs.read(Json::parse(m_host.load()).value_or(Json()));
}

} // namespace updraft::agent
