#include "updraft/fleet/FileJobBook.h"

#include "updraft/base/Crypto.h"
#include "updraft/files/Parcel.h"

#include <algorithm>
#include <utility>

namespace updraft::fleet
{

using base::Crypto;
using base::Json;
using base::Time;
using files::FileBook;
using State = FileBook::State;

files::Operation FileJobBook::operation(const Command& c, const std::string& by, const std::string& within)
{
    files::Operation op = c.fileJob.op;

    op.command = c.id;
    op.by = by;
    op.account = c.account;
    op.bytes = c.fileJob.size;
    op.within = within;

    return op;
}

void FileJobBook::add(const Command& c, std::uint64_t number)
{
    Job job;

    job.number = number;
    job.size = c.fileJob.size;
    job.key = c.fileJob.key;
    job.readers = c.fileJob.readers;
    job.until = c.expires + kLonger;

    m_jobs[c.id] = std::move(job);
}

FileJobBook::Job* FileJobBook::find(const std::string& command)
{
    const auto it = m_jobs.find(command);

    return it == m_jobs.end() ? nullptr : &it->second;
}

bool FileJobBook::late(const std::string& command, base::TimePoint now) const
{
    const auto it = m_jobs.find(command);

    return it == m_jobs.end() || it->second.until < now;
}

// One that the queue no longer knows was over before anybody could say so.
std::vector<FileJobBook::Ended> FileJobBook::over(const std::vector<FileBook::Row>& rows)
{
    std::vector<Ended> out;

    for (const auto& [command, job] : m_jobs)
    {
        const auto isIt = [&command, &job](const FileBook::Row& row)
        {
            return row.op.number == job.number && row.op.command == command;
        };

        const auto row = std::ranges::find_if(rows, isIt);

        if (row != rows.end() && !row->over())
        {
            continue;
        }

        const State state = row == rows.end() ? State::Removed : row->state;

        out.push_back(
        {
            command, state == State::Done ? "applied" : "failed",
            state == State::Failed ? row->code
            : state == State::Done ? ""
                                   : "cancelled"
        });
    }

    for (const Ended& one : out)
    {
        m_jobs.erase(one.command);
    }

    return out;
}

files::ParcelOut::Lock FileJobBook::locked(const std::string& command, const std::string& machine, std::string key,
                                           const std::vector<std::string>& readers, const MachineLetter::Sign& sign,
                                           const SealedLetter::Seed& seed)
{
    files::ParcelOut::Lock out;

    out.letter = MachineLetter::make(MachineLetter::aboutParcel(command, machine), key, readers, sign, seed);
    out.key = std::move(key);

    return out;
}

Json FileJobBook::json(const Job& job)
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

FileJobBook::Job FileJobBook::readJob(const Json& json)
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

Json FileJobBook::toJson() const
{
    Json all = Json::Object{};

    for (const auto& [command, job] : m_jobs)
    {
        all.set(command, json(job));
    }

    return all;
}

void FileJobBook::read(const Json& json)
{
    for (const auto& [command, job] : json.object())
    {
        m_jobs.emplace(command, readJob(job));
    }
}

} // namespace updraft::fleet
