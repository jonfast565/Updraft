#include "updraft/fleet/QueueRecord.h"

#include "updraft/base/Crypto.h"
#include "updraft/files/Listed.h"
#include "updraft/fleet/Rights.h"

#include <algorithm>
#include <utility>

namespace updraft::fleet
{

using base::Json;
using base::Time;
using files::FileBook;
using files::Listed;

Json QueueRecord::make(const std::vector<FileBook::Row>& rows, const std::string& machine,
                       const std::vector<std::string>& readers, const MachineLetter::Sign& sign,
                       const SealedLetter::Seed& seed, base::TimePoint now)
{
    const std::string sealed =
        MachineLetter::make(MachineLetter::aboutQueue(machine), letter(rows, now).dump(), readers, sign, seed);

    return open(rows).set("type", "files").set("machine", machine).set("sealed", base::Crypto::toBase64(sealed));
}

Json QueueRecord::open(const std::vector<FileBook::Row>& rows)
{
    Json jobs = Json::Array{};
    int open = 0;
    int known = 0;
    std::int64_t far = 0;

    for (const FileBook::Row& row : rows)
    {
        const Listed one = Listed::of(row, {});
        const int thousandths = one.thousandths();

        if (!one.over())
        {
            ++open;
            known += thousandths >= 0 ? 1 : 0;
            far += std::max(0, thousandths);
        }

        if (!one.command.empty() && !one.over())
        {
            jobs.push(Json()
                          .set("command", one.command)
                          .set("number", std::int64_t(one.number))
                          .set("state", FileBook::name(one.state))
                          .set("thousandths", thousandths));
        }
    }

    return Json().set("open", open).set("thousandths", known > 0 ? far / known : -1).set("jobs", std::move(jobs));
}

// What runs first, then what waits, and of what is over the latest.
Json QueueRecord::letter(std::vector<FileBook::Row> rows, base::TimePoint now)
{
    const auto place = [](const FileBook::Row& row)
    {
        const int kind = row.state == FileBook::State::Running ? 0 : row.over() ? 2 : 1;

        return std::pair(kind, kind == 2 ? -std::int64_t(row.op.number) : std::int64_t(row.op.number));
    };

    const auto before = [&](const FileBook::Row& a, const FileBook::Row& b)
    {
        return place(a) < place(b);
    };

    std::ranges::sort(rows, before);

    Json all = Json::Array{};

    std::size_t bytes = 0;
    for (const FileBook::Row& row : rows)
    {
        constexpr std::size_t kMostBytes = 64 * 1024;
        Json one = Listed::of(row, {}).toJson();

        bytes += one.dump().size();

        if (all.size() >= kListed || bytes > kMostBytes)
        {
            break;
        }

        all.push(std::move(one));
    }

    const auto more = std::int64_t(rows.size() - all.size());

    return Json().set("at", Time::toIso(now)).set("operations", std::move(all)).set("more", more);
}

std::vector<std::string> QueueRecord::readers(const Trust& trust, base::TimePoint now)
{
    constexpr std::size_t kMost = 64;
    std::vector<std::string> keys;

    for (const Account& account : trust.file() ? trust.file()->accounts : std::vector<Account>{})
    {
        const bool may =
            account.kind == Account::Kind::Person && (Rights::may(account, CommandAction::Files) ||
                                                      Rights::may(account, CommandAction::FileJob));
        for (const AccountCertificate& one : may ? account.certificates : std::vector<AccountCertificate>{})
        {
            if (one.valid(now) && keys.size() < kMost)
            {
                keys.push_back(one.key);
            }
        }
    }

    return keys;
}

} // namespace updraft::fleet
