#include "updraft/legacy/FileOrders.h"

#include "updraft/base/Crypto.h"
#include "updraft/files/Parcel.h"
#include "updraft/files/ParcelIn.h"
#include "updraft/files/ParcelOut.h"
#include "updraft/fleet/BuildFolder.h"
#include "updraft/fleet/QueueRecord.h"
#include "updraft/fleet/Rights.h"
#include "updraft/legacy/PostShelf.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/SealedLetter.h"
#include "updraft/model/Signature.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using base::Crypto;
using base::Json;
using files::FileBook;
using Outcome = Commands::Outcome;

FileOrders::FileOrders(Around around, DiskCalls& calls, const std::string& folder)
    : m_around(std::move(around)),
      m_work(std::make_unique<FileWork>(m_around.host, calls, m_around.config.files, folder)),
      m_kept(m_around.host, folder, "filejobs")
{
    m_jobs.read(m_kept.load());

    const auto mayStill = [this](const files::Operation& op)
    {
        return allowed(op);
    };

    m_work->trim(mayStill);
}

// Who asked for it may have lost the right since.
bool FileOrders::allowed(const files::Operation& op) const
{
    if (!op.within.empty() && op.within != buildFolder())
    {
        return false;
    }

    const auto& file = m_around.trust.file();
    const Account* account = file ? file->find(op.account) : nullptr;

    return account && fleet::Rights::may(*account, op.command.empty() ? fleet::CommandAction::Files
                                                                      : fleet::CommandAction::FileJob);
}

// As the fleet writes it.
std::string FileOrders::buildFolder() const
{
    const std::string& folder = m_around.config.buildFolder;

    return folder.empty() ? folder : m_work->disk().names().path(folder);
}

std::string FileOrders::changeRefusal(bool needsTwo) const
{
    if (!m_around.config.files.change)
    {
        return "files-change-off";
    }

    // whoever writes files can do alone what is wanted from two
    const auto& file = m_around.trust.file();

    return file && !file->twoPersonActions.empty() && !needsTwo ? "cosign" : "";
}

Outcome FileOrders::job(const fleet::Command& c, const fleet::ApprovedBy& by)
{
    if (const std::string why = c.fileJob.op.changes() ? changeRefusal(c.needsTwo) : std::string(); !why.empty())
    {
        return { "refused", why };
    }

    std::string within;

    if (const std::string why = fleet::BuildFolder::refusal(m_around.trust, c, buildFolder(), &within); !why.empty())
    {
        return { "refused", why };
    }

    const std::uint64_t number = m_work->add(fleet::FileJobBook::operation(c, by.describe(), within));

    if (number == 0)
    {
        return { "refused", "busy" };
    }

    m_jobs.add(c, number);

    // From here on it is known here, and goes on if this computer stops: it is not interrupted then.
    if (m_kept.save(m_jobs.toJson()))
    {
        std::erase(m_around.state.commands.open, c.id);
        m_around.save();
    }

    Outcome how
    {
        "applied",
        "queued"
    };

    run(c.id, &how);
    return how;
}

std::optional<Outcome> FileOrders::control(const fleet::JobControl& job)
{
    using Op = fleet::JobControl::Op;
    std::uint64_t number = job.operation;

    for (const FileBook::Row& row : m_work->rows())
    {
        number = number == 0 && !job.command.empty() && row.op.command == job.command && !row.over() ? row.op.number
                                                                                                     : number;
    }

    if (number == 0)
    {
        return std::nullopt;
    }

    const bool done = job.op == Op::Stop    ? m_work->remove(number)
                      : job.op == Op::Pause ? m_work->pause(number)
                                            : m_work->resume(number);

    settle({}, nullptr);
    return done ? Outcome{ "applied", "" }
                : Outcome
                {
                    "refused", job.op == Op::Stop    ? "no-job"
                               : job.op == Op::Pause ? "already-paused"
                                                     : "not-paused"
                };
}

void FileOrders::again()
{
    for (const FileBook::Row& row : m_work->rows())
    {
        if (!row.op.command.empty() && row.state == FileBook::State::Away)
        {
            m_jobs.late(row.op.command, m_around.host.now()) ? m_work->remove(row.op.number)
                                                             : m_work->resume(row.op.number);
        }
    }
}

void FileOrders::work()
{
    again();
    run({}, nullptr);
}

void FileOrders::run(const std::string& mine, Outcome* how)
{
    m_work->carryJobs(std::shared_ptr<files::Courier>(std::shared_ptr<void>(), this)); // it lives longer

    int still = 0;

    for (auto did = m_work->step(); did != FileWork::Did::Nothing && still < kPatience; did = m_work->step())
    {
        still = did == FileWork::Did::Waited ? still + 1 : 0;

        if (m_around.host.uptimeSeconds() - m_saidAt >= kTellEvery)
        {
            sayNow();
        }
    }

    if (still >= kPatience)
    {
        m_work->rest();
    }

    m_work->carryJobs(nullptr);
    settle(mine, how);
}

void FileOrders::settle(const std::string& mine, Outcome* how)
{
    const auto over = m_jobs.over(m_work->rows());

    for (const auto& one : over)
    {
        if (how && one.command == mine)
        {
            *how = { one.outcome, one.code };

            continue;
        }

        m_around.tell(one.command, { one.outcome, one.code });
    }

    if (!over.empty())
    {
        m_around.save();
        m_kept.save(m_jobs.toJson());
    }
}

// Whoever waits for it sees how far it is. The first time a while after it began: what is short needs no such words.
void FileOrders::sayNow()
{
    const bool first = m_saidAt == 0;

    m_saidAt = m_around.host.uptimeSeconds();

    if (const auto now = first ? std::nullopt : report())
    {
        m_around.say(*now);
    }
}

std::string FileOrders::signature(std::string_view text) const
{
    const auto made = Signature::make(DocumentKind::Files, text, m_around.state.member.key);

    return made ? made->signature : std::string();
}

std::optional<Json> FileOrders::report() const
{
    if (!m_around.state.member.joined())
    {
        return std::nullopt;
    }

    const auto rows = m_work->rows();
    base::TimePoint last{};

    for (const FileBook::Row& row : rows)
    {
        last = std::max({ last, row.changed, row.told });
    }

    const auto sign = [this](std::string_view text)
    {
        return signature(text);
    };

    return fleet::QueueRecord::make(rows, m_around.machine,
                                    fleet::QueueRecord::readers(m_around.trust, m_around.host.now()), sign,
                                    SealedLetter::workedOut(m_around.state.member.key), last);
}

std::shared_ptr<files::Courier::Incoming> FileOrders::incoming(const files::Operation& operation)
{
    const auto* const job = m_jobs.find(operation.command);

    if (!job)
    {
        return nullptr;
    }

    const auto nobodySleeps = [] {};

    return std::make_shared<files::ParcelIn>(files::ParcelIn::From
    {
        std::make_shared<files::Latch>(),
        std::make_shared<PostShelf>(m_around.post, operation.command),
        job->key,
        job->size,
        nobodySleeps,
        kAtOnce
    });
}

std::shared_ptr<files::Courier::Outgoing> FileOrders::outgoing(const files::Operation& operation)
{
    if (!m_jobs.find(operation.command))
    {
        return nullptr;
    }

    const auto locked = [this, command = operation.command](const std::string& list)
    {
        return lockFor(command, list);
    };

    const auto nobodySleeps = [] {};

    return std::make_shared<files::ParcelOut>(files::ParcelOut::To
    {
        std::make_shared<files::Latch>(),
        std::make_shared<PostShelf>(m_around.post, operation.command),
        locked,
        nobodySleeps,
        kAtOnce
    });
}

// No random number of an old system is good enough for a key, so it is worked out from the computer's own secret and
// what only this parcel has: the command, and a list that names every file with its size and its date.
files::ParcelOut::Lock FileOrders::lockFor(const std::string& command, const std::string& list)
{
    auto* const job = m_jobs.find(command);
    const std::string hash = Crypto::sha256Hex(list);

    if (!job)
    {
        return {};
    }

    if (job->list != hash)
    {
        const auto sign = [this](std::string_view text)
        {
            return signature(text);
        };

        std::string key = Crypto::hmacSha256(
            "updraft old parcel key v1\n" + command + "\n" + m_around.machine + "\n" + hash, secret());

        job->lock = fleet::FileJobBook::locked(command, m_around.machine, std::move(key), job->readers, sign,
                                               SealedLetter::workedOut(m_around.state.member.key));
        job->list = hash;
        m_kept.save(m_jobs.toJson());
    }

    return job->lock;
}

} // namespace updraft::legacy
