#include "SecondApproval.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <algorithm>
#include <iostream>

using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using namespace updraft::fleet;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

}

int SecondApproval::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

std::string SecondApproval::pushProblem(const updraft::Trust& trust, CommandAction action, const std::string& secretKey,
                                        bool needsTwo, bool longer)
{
    const std::string why = Rights::approvalProblem(
        trust, action, KeyFingerprint::of(CommandSigner::publicKeyOf(secretKey)), needsTwo, longer);

    return why.ends_with("needs two approvals.") ? why + " Add --two-people to leave it waiting for the second person."
                                                 : why;
}

std::int64_t SecondApproval::highestWaitingSerial(const Json& answer, const std::string& account)
{
    std::int64_t best = 0;

    for (const CommandReview& r : CommandReview::openAll(answer, {}, Time::now(), nullptr))
    {
        if (r.command().account == account)
        {
            best = std::max(best, r.command().serial);
        }
    }

    return best;
}

int SecondApproval::pushFirst(const Call& call, const Command& c, const std::string& secretKey, bool dryRun)
{
    const std::string envelope = CommandSigner::approveFirst(c, secretKey);

    if (envelope.empty())
    {
        return fail("could not approve the command with that key");
    }

    if (dryRun)
    {
        std::cout << envelope << "\n";
        return kOk;
    }

    const Json body = Json().set("envelope", Json::parse(envelope).value_or(Json()));
    std::string why;
    const auto sent = call("POST", "/admin/pending", body.dump(), &why);
    if (!sent)
    {
        return fail(why);
    }

    std::cout << "waiting for a second approval: " << c.id << " (serial " << c.serial << "), until "
              << Time::toIso(c.expires) << "\n"
              << "no machine gets it before another person has run: updraftctl fleet approve " << c.id << "\n";
    return kOk;
}

std::optional<std::vector<CommandReview>> SecondApproval::waiting(std::string* error, Json* raw) const
{
    const auto answer = m_call("GET", "/admin/pending", {}, error);

    if (!answer)
    {
        return std::nullopt;
    }

    if (raw)
    {
        *raw = *answer;
    }

    int unreadable = 0;
    auto list = CommandReview::openAll(*answer, m_opt.trust, Time::now(), &unreadable);

    if (unreadable > 0)
    {
        std::cerr << "warning: " << unreadable << " waiting command(s) this version cannot read were left out\n";
    }

    return list;
}

int SecondApproval::pending() const
{
    std::string why;
    Json raw;
    const auto list = waiting(&why, &raw);

    if (!list)
    {
        return fail(why);
    }

    if (m_opt.json)
    {
        std::cout << raw.dump(4) << "\n";
        return kOk;
    }

    if (list->empty())
    {
        std::cout << "nothing is waiting for a second approval\n";
        return kOk;
    }

    for (const CommandReview& r : *list)
    {
        const std::string problem = r.problem(Time::now());

        std::cout << r.command().id << "  " << CommandCodec::actionName(r.command().action) << "  "
                  << CommandReview::targetsText(r.command()) << "  approved first by " << r.firstText() << "  until "
                  << Time::toIso(r.command().expires) << "\n";

        if (!problem.empty())
        {
            std::cout << "    " << problem << "\n";
        }
    }

    return kOk;
}

// All of it, from the approved bytes; long texts (a script, answer files) in full, each line marked so that nothing in
// them can pass for a line of this program's own.
void SecondApproval::print(const CommandReview& r)
{
    std::cout << "What you are asked to approve:\n";

    for (const CommandReview::Fact& f : r.facts())
    {
        std::cout << "  " << f.name << ": " << Text::replaceAll(f.value, "\n", "\n      ") << "\n";
    }

    for (const CommandReview::Fact& t : r.texts())
    {
        std::cout << "\n" << t.name << ":\n  | " << Text::replaceAll(t.value, "\n", "\n  | ") << "\n";
    }

    std::cout << std::endl;
}

// Any key of theirs opens it, also the one from before a renewal.
bool SecondApproval::openScript(CommandReview* r, std::string* why) const
{
    for (const std::string& key : updraft::keys::ApprovalKey::opening(m_opt.keyFile, why))
    {
        if (r->command().action == CommandAction::FileJob)
        {
            if (auto job = updraft::sealed_script::ScriptSealer::openFileJob(r->command(), key, why))
            {
                return r->setFileJob(std::move(*job)), true;
            }

            continue;
        }

        if (const auto script = updraft::sealed_script::ScriptSealer::open(r->command(), key, why))
        {
            return r->setScript(*script), true;
        }
    }

    return false;
}

bool SecondApproval::confirmed(const std::string& question) const
{
    if (m_opt.yes)
    {
        return true;
    }

    std::cout << question << " Type yes to go on: " << std::flush;

    std::string answer;

    return std::getline(std::cin, answer) && Text::lower(Text::trimmed(answer)) == "yes";
}

int SecondApproval::approve() const
{
    if (m_opt.id.empty())
    {
        std::cerr << "error: approve needs the command's id (updraftctl fleet pending)\n";
        return kUsage;
    }

    std::string why;
    const auto key = updraft::keys::ApprovalKey::find(m_opt.keyFile);

    if (!key.ok())
    {
        std::cerr << "error: " << key.error << "\n";
        return kUsage;
    }

    auto list = waiting(&why);

    if (!list)
    {
        return fail(why);
    }

    const auto matches = [&](const CommandReview& x)
    {
        return x.command().id == m_opt.id;
    };

    auto found = std::ranges::find_if(*list, matches);

    if (found == list->end())
    {
        return fail("no command " + m_opt.id + " is waiting (it may have expired, or been approved or denied)");
    }

    if (found->scriptUnread() && !openScript(&*found, &why))
    {
        return fail("what it does can't be read, so it can't be approved: " + why);
    }

    print(*found);

    if (const std::vector<std::string> older = found->overtakes(*list); !older.empty())
    {
        std::cout
            << "note: older commands wait for some of the same machines, which will refuse them once this one has run: "
            << Text::join(older, ", ") << "\n";
    }

    if (const std::string problem = found->problem(Time::now()); !problem.empty())
    {
        return fail(problem);
    }

    if (!confirmed("Approve it, so that these machines run it?"))
    {
        std::cout << "not approved; it still waits (updraftctl fleet deny " << m_opt.id << " withdraws it)\n";
        return kFail;
    }

    const CommandReview::Approval approval =
        found->approve(key.key, Time::now()); // the bytes shown above, not fetched again

    if (approval.body.empty())
    {
        return fail(approval.error);
    }

    if (!m_call("POST", "/admin/pending/" + m_opt.id + "/cosign", approval.body, &why))
    {
        return fail(why);
    }

    std::cout << "approved: " << m_opt.id << " has both approvals; machines pick it up at their next report\n";
    return kOk;
}

int SecondApproval::deny() const
{
    if (m_opt.id.empty())
    {
        std::cerr << "error: deny needs the command's id (updraftctl fleet pending)\n";
        return kUsage;
    }

    if (!CommandCodec::validId(m_opt.id))
    {
        return fail("that is not a command id");
    }

    if (!confirmed("Take " + m_opt.id + " off the list?"))
    {
        std::cout << "nothing changed\n";
        return kFail;
    }

    std::string why;
    if (!m_call("POST", "/admin/pending/" + m_opt.id + "/decline", "{}", &why))
    {
        return fail(why);
    }

    std::cout << "denied: " << m_opt.id
              << " is off the server's list; without a second approval no machine will run it\n";
    return kOk;
}
