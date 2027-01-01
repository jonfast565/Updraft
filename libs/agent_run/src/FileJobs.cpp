#include "updraft/agent_run/FileJobs.h"

#include "updraft/base/Crypto.h"
#include "updraft/files/MutexLatch.h"
#include "updraft/files/Parcel.h"
#include "updraft/files/ParcelIn.h"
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

std::string FileJobs::add(const fleet::Command& c, const std::string& by)
{
    files::Operation op = c.fileJob.op;

    op.command = c.id;
    op.by = by;
    op.account = c.account;
    op.bytes = c.fileJob.size;

    Job job;

    job.size = c.fileJob.size;
    job.key = c.fileJob.key;
    job.readers = c.fileJob.readers;
    job.until = c.expires + kLonger;

    {
        const std::lock_guard lock(m_lock); // until it is known here, nobody gets a courier for it

        job.number = m_files.desk().add(op);

        if (job.number == 0)
        {
            return "busy";
        }

        m_jobs[c.id] = std::move(job);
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

// One that the queue no longer knows was over before anybody could say so.
void FileJobs::look()
{
    const auto rows = m_files.rows();
    std::vector<std::pair<std::string, const FileBook::Row*>> over;

    {
        const std::lock_guard lock(m_lock);

        for (const auto& [command, job] : m_jobs)
        {
            const auto isIt = [&](const FileBook::Row& row)
            {
                return row.op.number == job.number && row.op.command == command;
            };

            const auto it = std::ranges::find_if(rows, isIt);
            if (it == rows.end() || it->over())
            {
                over.emplace_back(command, it == rows.end() ? nullptr : &*it);
            }
        }

        for (const auto& [command, row] : over)
        {
            m_jobs.erase(command);
        }
    }

    if (!over.empty())
    {
        keep();
    }

    for (const auto& [command, row] : over)
    {
        const bool done = row && row->state == State::Done;
        const bool failed = row && row->state == State::Failed;

        // never the detail: it has names in it
        m_host.ended(command, done ? "applied" : "failed", failed ? row->code : done ? "" : "cancelled");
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
            const auto it = m_jobs.find(row.op.command);

            late = it == m_jobs.end() || it->second.until < Time::now();
        }

        late ? m_files.desk().remove(row.op.number) : m_files.desk().resume(row.op.number);
    }
}

std::shared_ptr<files::Courier::Incoming> FileJobs::incoming(const files::Operation& operation)
{
    const std::lock_guard lock(m_lock);
    const auto it = m_jobs.find(operation.command);

    if (it == m_jobs.end())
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
        it->second.key,
        it->second.size,
        wake
    });
}

std::shared_ptr<files::Courier::Outgoing> FileJobs::outgoing(const files::Operation& operation)
{
    {
        const std::lock_guard lock(m_lock);

        const auto it = m_jobs.find(operation.command);
        if (it == m_jobs.end() || it->second.spare.letter.empty())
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
    const auto it = m_jobs.find(command);

    if (it == m_jobs.end())
    {
        return {};
    }

    Job& job = it->second;

    if (job.list != hash)
    {
        job.lock = std::exchange(job.spare, {});
        job.list = hash;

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

    return job.lock;
}

void FileJobs::makeSpares()
{
    const std::lock_guard lock(m_lock);

    for (auto& [command, job] : m_jobs)
    {
        if (job.readers.empty() || !job.spare.letter.empty())
        {
            continue;
        }

        const std::string about = fleet::MachineLetter::aboutParcel(command, m_host.machine);

        job.spare.key = Crypto::randomBytes(files::Parcel::kKey);
        job.spare.letter =
            fleet::MachineLetter::make(about, job.spare.key, job.readers, m_host.sign, SealedLetter::random());
    }
}

Json FileJobs::json(const Job& job)
{
    Json readers = Json::Array{};

    for (const std::string& reader : job.readers)
    {
        readers.push(Crypto::toBase64(reader));
    }

    return Json()
        .set("number", std::int64_t(job.number))
        .set("size", std::int64_t(job.size))
        .set("key", Crypto::toBase64(job.key))
        .set("readers", std::move(readers))
        .set("list", job.list)
        .set("back_key", Crypto::toBase64(job.lock.key))
        .set("letter", Crypto::toBase64(job.lock.letter))
        .set("until", Time::toIso(job.until));
}

FileJobs::Job FileJobs::read(const Json& json)
{
    constexpr std::size_t kMost = 64 * 1024;
    Job job;

    job.number = std::uint64_t(std::max<std::int64_t>(0, json["number"].asInt()));
    job.size = std::uint64_t(std::max<std::int64_t>(0, json["size"].asInt()));
    job.key = Crypto::fromBase64(json["key"].asString(), files::Parcel::kKey).value_or("");
    job.list = json["list"].asString();
    job.lock.key = Crypto::fromBase64(json["back_key"].asString(), files::Parcel::kKey).value_or("");
    job.lock.letter = Crypto::fromBase64Up(json["letter"].asString(), kMost).value_or("");
    job.until = Time::parseIso(json["until"].asString()).value_or(base::TimePoint{});

    for (const Json& reader : json["readers"].array())
    {
        job.readers.push_back(Crypto::fromBase64(reader.asString(), Crypto::kPublicKeyBytes).value_or(""));
    }

    return job;
}

void FileJobs::keep() const
{
    Json all = Json::Object{};

    {
        const std::lock_guard lock(m_lock);

        for (const auto& [command, job] : m_jobs)
        {
            all.set(command, json(job));
        }
    }

    m_host.keep(all.dump());
}

void FileJobs::load()
{
    const std::lock_guard lock(m_lock);

    const Json all = Json::parse(m_host.load()).value_or(Json());
    for (const auto& [command, job] : all.object())
    {
        m_jobs.emplace(command, read(job));
    }
}

} // namespace updraft::agent
