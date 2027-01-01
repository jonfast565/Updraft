#include "QueueReports.h"

#include "updraft/base/Crypto.h"
#include "updraft/files/Listed.h"
#include "updraft/fleet/Rights.h"
#include "updraft/model/SealedLetter.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using base::Json;
using base::Time;
using files::FileBook;
using files::Listed;

QueueReports::QueueReports(io::Scheduler& scheduler, Host host)
    : m_host(std::move(host)),
      m_timer(scheduler)
{
    const auto due = [this]
    {
        send();
    };

    m_timer.setCallback(due);
    m_timer.setRepeating(true);
}

// The first change is told at once, and the next ones together.
void QueueReports::changed()
{
    m_news = true;

    if (!m_timer.isActive())
    {
        m_timer.start(kEvery);
        send();
    }
}

void QueueReports::send()
{
    if (!m_news)
    {
        return m_timer.stop();
    }

    if (!m_host.ready())
    {
        return; // the server isn't there: one is enough when it is
    }

    const auto rows = m_host.rows();
    Json json = record(rows);
    const std::string sealed =
        fleet::MachineLetter::make(fleet::MachineLetter::aboutQueue(m_host.machine), letter(rows, Time::now()).dump(),
                                   m_host.readers(), m_host.sign, SealedLetter::random());

    m_news = false;
    m_host.send(json.set("type", "files").set("machine", m_host.machine).set("sealed", base::Crypto::toBase64(sealed)));
}

Json QueueReports::record(const std::vector<FileBook::Row>& rows)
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
Json QueueReports::letter(std::vector<FileBook::Row> rows, base::TimePoint now)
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

std::vector<std::string> QueueReports::readers(const Trust& trust, base::TimePoint now)
{
    constexpr std::size_t kMost = 64;
    std::vector<std::string> keys;

    for (const Account& account : trust.file() ? trust.file()->accounts : std::vector<Account>{})
    {
        const bool may =
            account.kind == Account::Kind::Person && (fleet::Rights::may(account, fleet::CommandAction::Files) ||
                                                      fleet::Rights::may(account, fleet::CommandAction::FileJob));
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

} // namespace updraft::agent
