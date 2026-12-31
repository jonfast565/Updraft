#include "CertVerb.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <chrono>
#include <optional>
#include <string>

using namespace updraft;
using base::Text;
using base::Time;
using certs::Issuer;

namespace
{

constexpr std::chrono::hours kEarly{ 24 }; // for clocks that are behind: old computers often don't know their time zone
const char* const kText =
    "usage: updraftctl cert root NAME [--out root.pem] [--key-out root.key]        the fleet's root; its key belongs offline, with a copy\n"
    "       updraftctl cert request ID [--server URL | --out ID.csr] [--key-out FILE]   make a key of your own and ask for its certificate\n"
    "       updraftctl cert status [--out round.json]                              who may approve, until when, and which requests wait\n"
    "       updraftctl cert issue ID.csr --may RIGHT,... [--label TEXT] [--service | --automation] [--machine ID]...\n"
    "                                                                              --automation: approves without a person; named machines only, 30 days\n"
    "       updraftctl cert renew [ID.csr]                                         every request that proves itself, or this one\n"
    "       updraftctl cert replace ID NEW.csr                                     its key was stolen: another account in its place, at once\n"
    "       updraftctl cert drop ID FINGERPRINT                                    end a certificate that was replaced\n"
    "       updraftctl cert revoke ID                                              end an account at once, for good\n"
    "       updraftctl cert allow ID --may RIGHT,... [--machine ID]...             change what an account may do, and where\n"
    "       updraftctl cert mode central|two-people|people                         how much needs a person, as a starting point\n"
    "       updraftctl cert two-people [ACTION,...]                                commands that need two people; none: no command does\n"
    "       updraftctl cert change-root --new-root FILE --new-root-key FILE        another root; machines follow by themselves\n"
    "       updraftctl cert publish FILE --server URL                              what came back from the computer with the root\n"
    "       updraftctl cert show FILE                                              a certificate, a request or a trust file\n"
    "Those that change the trust file take --root root.pem --root-key root.key, and one of --server URL, --trust trust.json, --round FILE --out FILE.\n"
    "Where a request is asked for, its account does too, if the request waits on the server. For a key that nothing proves, issue, replace and\n"
    "renew take --fingerprint: at least the first 8 characters, as whoever made the key reads them out, not as a server shows them.\n"
    "All that is given is compared, so give the whole one where much depends on it.\n"
    "RIGHT is policy, release, command:run-script, ... or commands for every command.\n";

}

const char* CertVerb::usage()
{
    return kText;
}

std::string CertVerb::day(base::TimePoint t)
{
    return Time::toIso(t).substr(0, 10);
}

int CertVerb::daysOf(Account::Kind k)
{
    return int(Account::lasts(k).count() / 24);
}

int CertVerb::daysOf(const Account& a)
{
    return int(a.nextLasts().count() / 24);
}

// What a person has to know who takes a key away: not every machine hears of it.
std::string CertVerb::atTheLatest(const Account* a)
{
    return !a || a->until() <= Time::now()
               ? std::string()
               : ". Machines that are off hear of it when they are back. For those that never do, the key ends on " +
                     day(a->until());
}

int CertVerb::fail(const std::string& why) const
{
    m_w.err << "error: " << why << "\n";
    return kFail;
}

int CertVerb::bad(const std::string& why) const
{
    m_w.err << "error: " << why << "\n" << kText;
    return kUsage;
}

std::optional<Issuer::Validity> CertVerb::validity(int days, std::string* why) const
{
    std::int64_t n = days;

    if (m_p.isSet("days") && (!Text::toInt64(m_p.value("days"), &n) || n < 1 || n > 2 * kRootDays))
    {
        *why = "--days takes a number of days";

        return std::nullopt;
    }

    const auto from = std::chrono::floor<std::chrono::seconds>(Time::now()) - kEarly;
    return Issuer::Validity
    {
        from,
        from + kEarly + std::chrono::hours(24 * n)
    };
}
