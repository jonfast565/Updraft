#include "DraftsCommand.h"

#include "Question.h"

#include "FleetCommand.h"
#include "FleetProfile.h"
#include "SealedCommand.h"
#include "SecondApproval.h"
#include "TrustOption.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandDraft.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/ApprovalKey.h"

#include <algorithm>
#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using namespace updraft::fleet;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
const char* const kPath = "/admin/drafts";
const char* const kText =
    "usage: updraftctl fleet drafts [list] [--json]\n"
    "       updraftctl fleet drafts show ID\n"
    "       updraftctl fleet drafts approve ID [--key FILE] [--two-people] [--leave-out]   (shows all of it, asks, then sends a command of yours that does the same)\n"
    "       updraftctl fleet drafts deny ID [--yes]\n";

} // namespace

int DraftsCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int DraftsCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

DraftsCommand::DraftsCommand(const CommandLine& p)
    : m_p(p),
      m_server(p.value("server")),
      m_token(FleetCommand::tokenFor(m_server, p.value("token-file")))
{}

std::optional<Json> DraftsCommand::call(const std::string& method, const std::string& path, const std::string& body,
                                        std::string* why) const
{
    return FleetCommand::call(m_server, m_token, method, path, body, why);
}

std::optional<std::vector<DraftsCommand::Draft>> DraftsCommand::waiting(std::string* why) const
{
    const auto answer = FleetCommand::callRaw(m_server, m_token, "GET", kPath, {},
                                              why); // as it is: what is cleaned for a terminal is another script

    if (!answer)
    {
        return std::nullopt;
    }

    std::vector<Draft> out;

    for (const Json& o : (*answer)["drafts"].array())
    {
        const auto text = [&o](const char* name)
        {
            return ApproverLabel::revealed(o[name].asString());
        };

        Draft draft
        {
            text("id"),
            text("by"),
            text("reason"),
            text("until"),
            {},
            {}
        };

        std::string problem;
        draft.command = CommandDraft::open(o["payload"].asString(), &problem);
        draft.problem = ApproverLabel::revealed(problem);
        out.push_back(std::move(draft));
    }

    return out;
}

std::optional<DraftsCommand::Draft> DraftsCommand::find(const std::string& id, std::string* why) const
{
    auto all = waiting(why);

    if (!all)
    {
        return std::nullopt;
    }

    const auto hasId = [&](const Draft& d)
    {
        return d.id == id;
    };

    const auto it = std::ranges::find_if(*all, hasId);
    if (it != all->end())
    {
        return std::move(*it);
    }

    *why = "no draft " + id + " is waiting (it may have expired, or been sent or denied)";
    return std::nullopt;
}

// Each line of a long text is marked, so that nothing in it can pass for a line of this program's own.
void DraftsCommand::print(const Draft& d)
{
    std::cout << "Drafted by " << d.by << ": " << Text::replaceAll(d.reason, "\n", "\n  | ") << "\n";

    if (!d.command)
    {
        std::cout << "It can't be approved: " << d.problem << "\n";
        return;
    }

    for (const CommandReview::Fact& f : CommandReview::factsOf(*d.command))
    {
        if (f.name != "Valid until")
        {
            std::cout << "  " << f.name << ": " << Text::replaceAll(f.value, "\n", "\n      ") << "\n";
        }
    }

    std::cout << "  Valid for: "
              << std::chrono::duration_cast<std::chrono::minutes>(d.command->expires - d.command->issued).count()
              << " minutes from when it is approved\n";

    for (const CommandReview::Fact& t : CommandReview::textsOf(*d.command))
    {
        std::cout << "\n" << t.name << ":\n  | " << Text::replaceAll(t.value, "\n", "\n  | ") << "\n";
    }

    std::cout << std::endl;
}

bool DraftsCommand::confirmed(const std::string& question) const
{
    return m_p.isSet("yes") || Question::yes(question);
}

int DraftsCommand::list() const
{
    std::string why;

    if (m_p.isSet("json"))
    {
        const auto all = call("GET", kPath, {}, &why);

        if (!all)
        {
            return fail(why);
        }

        std::cout << all->dump(4) << "\n";
        return kOk;
    }

    const auto all = waiting(&why);

    if (!all)
    {
        return fail(why);
    }

    for (const Draft& d : *all)
    {
        std::cout << d.id << "  "
                  << (d.command ? CommandCodec::actionName(d.command->action) + "  " +
                                      ApproverLabel::revealed(CommandReview::targetsText(*d.command))
                                : "can't be approved: " + d.problem)
                  << "  drafted by " << d.by << "  until " << d.until << "\n";
    }

    if (all->empty())
    {
        std::cout << "no draft is waiting\n";
    }

    return kOk;
}

int DraftsCommand::show(const std::string& id) const
{
    std::string why;
    const auto found = find(id, &why);

    if (!found)
    {
        return fail(why);
    }

    print(*found);
    return kOk;
}

int DraftsCommand::approve(const std::string& id) const
{
    std::string why;
    const auto found = find(id, &why);

    if (!found)
    {
        return fail(why);
    }

    if (!found->command)
    {
        return fail("it can't be approved: " + found->problem);
    }

    const auto key = updraft::keys::ApprovalKey::find(m_p.value("key"));

    if (!key.ok())
    {
        return bad(key.error);
    }

    const auto trust = TrustOption::find(m_p, TrustOption::fromServer(m_server), &why);

    if (!trust)
    {
        return fail(why);
    }

    const bool needsTwo = m_p.isSet("two-people");
    const bool script = found->command->action == CommandAction::RunScript;

    if (why = SecondApproval::pushProblem(*trust, found->command->action, key.key, needsTwo,
                                          found->command->unusuallyLong());
        !why.empty())
    {
        return fail(why);
    }

    print(*found);

    // The server could show one draft and hand out another the next time, so nobody says yes before they have read this
    // one.
    if (!Question::yes("Approve it, so that these machines run it?"))
    {
        std::cout << "not approved; it still waits\n";
        return kFail;
    }

    // their serials are taken
    const auto sent = call("GET", "/admin/commands", {}, &why);
    const auto pending = sent ? call("GET", "/admin/pending", {}, &why) : std::nullopt;

    if (!pending)
    {
        return fail(why);
    }

    const std::string account = TrustOption::accountOf(*trust, key.key);
    const std::int64_t last = std::max(
        CommandBuilder::highestSerial((*sent)["commands"], account, CommandVerifier::highestAllowedSerial(Time::now())),
        SecondApproval::highestWaitingSerial(*pending, account));
    auto built = CommandBuilder::again(
        *found->command, { found->command->allMachines, found->command->hostGroups, found->command->machines },
        Time::now(), last);

    if (built.command)
    {
        built.command->account = account; // before it is sealed: what is sealed is checked whole
    }

    if (needsTwo)
    {
        built = CommandBuilder::byTwoPeople(std::move(built));
    }

    if (script)
    {
        const auto sealed = SealedCommand::prepare(m_p, { m_server, m_p.value("token-file") }, &why);

        if (!sealed)
        {
            return fail(why);
        }

        if (!sealed->agreed({ found->command->allMachines, found->command->hostGroups, found->command->machines },
                            m_p.isSet("leave-out")))
        {
            std::cout << "not approved; it still waits\n";
            return kFail;
        }

        built = sealed->seal(std::move(built), key.key, *trust, m_p.isSet("leave-out"));
    }

    if (!built.command)
    {
        return fail(built.error);
    }

    if (needsTwo)
    {
        const auto admin =
            [this](const std::string& method, const std::string& path, const std::string& body, std::string* error)
        {
            return call(method, path, body, error);
        };

        if (const int rc = SecondApproval::pushFirst(admin, *built.command, key.key, false); rc != kOk)
        {
            return rc;
        }
    }
    else
    {
        const std::string envelope = CommandSigner::sign(*built.command, key.key);

        if (envelope.empty())
        {
            return fail("could not approve the command with that key");
        }

        if (!call("POST", "/admin/commands", envelope, &why))
        {
            return fail(why);
        }

        std::cout << "queued " << built.command->id << " (serial " << built.command->serial
                  << "); machines pick it up at their next report\n";
    }

    const std::string settled = std::string(kPath) + "/" + updraft::base::Url::percentEncode(id) + "/sent";
    if (!call("POST", settled, Json().set("command", built.command->id).dump(), &why))
    {
        return fail("the command was sent, but the draft still waits (" + why +
                    "): deny it, or it could be sent twice");
    }

    return kOk;
}

int DraftsCommand::deny(const std::string& id) const
{
    if (!confirmed("Take draft " + ApproverLabel::revealed(id) + " off the list?"))
    {
        std::cout << "nothing changed\n";
        return kFail;
    }

    std::string why;
    if (!call("POST", std::string(kPath) + "/" + updraft::base::Url::percentEncode(id) + "/decline", "{}", &why))
    {
        return fail(why);
    }

    std::cout << "denied: no machine runs it\n";
    return kOk;
}

int DraftsCommand::run(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl fleet drafts",
                     "Commands that an AI client proposed and that wait for a person's approval");
    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "key", "file", "approve: your approval key (default: the one saved on this computer)", "" })
        .add({ "two-people", "", "approve: leave the command waiting until a second person has approved it", "" })
        .add(
        {
            "leave-out", "",
            "approve, a script: send it without the machines that can't be sent one (nobody vouched for their keys)", ""
        })
        .add({ "yes", "", "deny: do not ask", "" })
        .add({ "json", "", "list: print the server's answer", "" })
        .positionals(0, 2, "list|show|approve|deny");
    TrustOption::add(&line);

    std::string why;
    if (!line.parse(args, &why))
    {
        return bad(why);
    }

    if (line.helpRequested())
    {
        std::cout << kText << "\n" << line.helpText();
        return kOk;
    }

    FleetProfile::fill(&line);

    if (!line.isSet("server"))
    {
        return bad("--server is needed");
    }

    const auto& words = line.positional();
    const std::string verb = words.empty() ? "list" : words[0];
    const DraftsCommand command(line);

    if (verb == "list" && words.size() < 2)
    {
        return command.list();
    }

    if (words.size() != 2)
    {
        return bad(verb == "list" ? "list takes no id" : verb + " needs one draft's id (updraftctl fleet drafts)");
    }

    if (verb == "show")
    {
        return command.show(words[1]);
    }

    if (verb == "approve" && line.isSet("yes"))
    {
        return bad("--yes is for deny: nobody has approved what a draft says before you read it here");
    }

    if (verb == "approve")
    {
        return command.approve(words[1]);
    }

    if (verb == "deny")
    {
        return command.deny(words[1]);
    }

    return bad("\"" + verb + "\" is not something to do with a draft");
}
