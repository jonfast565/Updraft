#include "PushVerb.h"

#include "fleet/AutomaticPush.h"
#include "fleet/OutputFollower.h"
#include "NamedMachines.h"
#include "push/GuardedPush.h"
#include "push/PushActions.h"
#include "Question.h"
#include "ResultsCommand.h"
#include "SealedCommand.h"
#include "SecondApproval.h"
#include "SnapshotFirst.h"
#include "TimesOption.h"
#include "TrustOption.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/keys/ApprovalKey.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <utility>

int PushVerb::run() const
{
    using namespace updraft::fleet;
    const auto action = CommandCodec::actionFromName(m_p.value("action"));

    if (!action)
    {
        std::cerr
            << "error: --action must be install, rollback, uninstall, check-now, pause, resume, run-script, fetch, netboot, packages, vm, job, macro, restart, collect, file-job, wake, message or local-account\n";
        return kUsage;
    }

    if (const std::string bad = ResultsCommand::badOptions(m_p); !bad.empty())
    {
        std::cerr << "error: " << bad << "\n";
        return kUsage;
    }

    const auto content = PushActions::of(*action, m_p);

    if (TimesOption::wanted(m_p) && !content->repeats())
    {
        std::cerr << "error: only a script can run at times of its own\n";
        return kUsage;
    }

    if (!content->read())
    {
        return kUsage;
    }

    if (m_p.isSet("automatic"))
    {
        return content->confirmed() ? AutomaticPush(m_p, m_admin).run(*content) : kUsage;
    }

    Way way;
    way.action = *action;

    if (const int rc = readTarget(&way.target); rc != kOk)
    {
        return rc;
    }

    const bool guarded = SnapshotFirst::wanted(m_p);

    way.first = guarded ? SnapshotFirst::from(m_p, *action) : std::nullopt;

    if ((guarded && !way.first) || !content->confirmed())
    {
        return kUsage;
    }

    if (const int rc = readApproval(*content, &way); rc != kOk)
    {
        return rc;
    }

    return buildAndSend(*content, &way);
}

int PushVerb::readTarget(updraft::fleet::CommandTarget* target) const
{
    target->all = m_p.isSet("all");
    target->groups = m_p.values("group");
    target->machines = m_p.values("machine");

    const bool search = m_p.isSet("where") || m_p.isSet("tag");

    if (int(target->all) + int(!target->groups.empty()) + int(!target->machines.empty()) + int(m_p.isSet("where")) +
            int(m_p.isSet("tag")) !=
        1)
    {
        std::cerr
            << "error: choose exactly one of --all, --group G (repeatable), --machine ID (repeatable), --tag T (repeatable), --where CONDITION\n";
        return kUsage;
    }

    if (!search)
    {
        return kOk;
    }

    std::string why;
    const auto currentFound = found(condition(), &why);

    if (!currentFound)
    {
        return fail(why);
    }

    for (const updraft::base::Json& m : (*currentFound)["machines"].array())
    {
        target->machines.push_back(m["id"].asString());

        if (!m["evidence"].asString().empty())
        {
            std::cerr << "  " << m["id"].asString() << "  "
                      << (m["label"].asString().empty() ? "-" : m["label"].asString()) << "  "
                      << m["evidence"].asString() << "\n";
        }
    }

    std::cerr << summary(*currentFound) << "\n";

    if (target->machines.empty())
    {
        return fail("no machine matches: nothing was approved or sent");
    }

    std::cerr << "The fleet server says that these match:\n";
    NamedMachines::read(m_p, m_p.value("server")).show(target->machines);
    return Question::yes("Approve it for them?") ? kOk : fail("not approved");
}

int PushVerb::readApproval(const PushAction& content, Way* way) const
{
    way->key = updraft::keys::ApprovalKey::find(m_p.value("key"));

    if (!way->key.ok())
    {
        std::cerr << "error: " << way->key.error << "\n";
        return kUsage;
    }

    std::string why;

    way->needsTwo = m_p.isSet("two-people");
    way->trust = TrustOption::find(m_p, TrustOption::fromServer(m_p.value("server")), &why);

    if (way->trust)
    {
        way->account = TrustOption::accountOf(*way->trust, way->key.key);
        why = problem(content, *way);
    }

    if (!why.empty())
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    return kOk;
}

std::string PushVerb::problem(const PushAction& content, const Way& way)
{
    if (const std::string why =
            SecondApproval::pushProblem(*way.trust, way.action, way.key.key, way.needsTwo, content.unusuallyLong());
        !why.empty() || !way.first)
    {
        return why;
    }

    // the snapshot is waited for here, which a second person's review could make take hours
    if (way.needsTwo)
    {
        return "--snapshot-first can't be used with --two-people: push the snapshot on its own, then this command";
    }

    return SecondApproval::pushProblem(*way.trust, updraft::fleet::CommandAction::Vm, way.key.key, false);
}

int PushVerb::minutesOf(const PushAction& content, const Way& way) const
{
    return m_p.isSet("valid-for") ? std::atoi(m_p.value("valid-for").c_str())
           : way.first            ? OutputFollower::kGuardedMinutes
                                  : content.minutes();
}

updraft::fleet::BuiltCommand PushVerb::build(const PushAction& content, const Way& way, std::int64_t last) const
{
    auto clear = content.build({ way.target, updraft::base::Time::now(), last, way.minutes });

    if (clear.command)
    {
        clear.command->account = way.account; // before it is sealed: what is sealed is checked whole
    }

    if (way.needsTwo)
    {
        clear = updraft::fleet::CommandBuilder::byTwoPeople(clear);
    }

    return way.sealed ? way.sealed->seal(std::move(clear), way.key.key, *way.trust, m_p.isSet("leave-out")) : clear;
}

int PushVerb::buildAndSend(PushAction& content, Way* way) const
{
    std::string why;
    const auto existing = m_admin.call("GET", "/admin/commands", {}, &why);

    if (!existing)
    {
        return fail(why);
    }

    way->minutes = minutesOf(content, *way);

    if (content.sealed())
    {
        way->sealed = SealedCommand::prepare(m_p, m_p.value("server"), &why);

        if (!way->sealed)
        {
            return fail(why);
        }
    }

    const auto waiting =
        way->needsTwo ? m_admin.call("GET", "/admin/pending", {}, &why) : std::nullopt; // their serials are taken too

    if (way->needsTwo && !waiting)
    {
        return fail(why);
    }

    std::int64_t last = std::max(GuardedPush::highestSerial(*existing, way->account),
                                 waiting ? SecondApproval::highestWaitingSerial(*waiting, way->account) : 0);
    auto built = build(content, *way, last);

    if (built.command && way->sealed && !way->sealed->agreed(way->target, m_p.isSet("leave-out")))
    {
        return fail("not approved");
    }

    if (built.command && way->first)
    {
        // the push is known to be good before the snapshot is asked for
        if (const int rc = GuardedPush(m_p, m_admin).snapshot(*way->first, way->key.key, way->account, &last);
            rc != kOk)
        {
            return rc;
        }

        built = build(content, *way, last);
    }

    if (!built.command)
    {
        std::cerr << "error: " << built.error << "\n";
        return kUsage;
    }

    if (why = content.bring(); !why.empty())
    {
        return fail(why);
    }

    built = build(content, *way, last);

    const int rc = !built.command  ? fail(built.error)
                   : way->needsTwo ? pushFirst(built, way->key.key)
                                   : send(content, *way, *built.command);

    if (rc != kOk)
    {
        content.takeBack(); // does nothing once a command names it
    }

    return rc;
}

int PushVerb::send(const PushAction& content, const Way& way, const updraft::fleet::Command& command) const
{
    const std::string envelope = updraft::fleet::CommandSigner::sign(command, way.key.key);

    if (envelope.empty())
    {
        return fail("could not approve the command with that key");
    }

    if (m_p.isSet("dry-run"))
    {
        std::cout << envelope << "\n";
        return kOk;
    }

    std::string why;
    const auto sent = m_admin.call("POST", "/admin/commands", envelope, &why);

    if (!sent)
    {
        return fail(why);
    }

    const auto reader = SealedCommand::reader(m_p, &why);

    if (!reader)
    {
        return fail(why + " (the command was sent)");
    }

    const std::string id = (*sent)["id"].asString();

    if (way.sealed)
    {
        reader->expect(id);
    }

    std::ostream& say = m_p.isSet("wait") ? std::cerr : std::cout; // with --wait, stdout is the results alone

    say << "queued " << id << " (serial " << command.serial << "); machines pick it up at their next report\n";

    content.sayQueued(id, say);

    if (way.first)
    {
        return GuardedPush(m_p, m_admin).after(*way.first, id, *reader);
    }

    sayNext(content, way, id, say);
    return m_p.isSet("wait") ? ResultsCommand::afterPush(m_p, id, reader) : kOk;
}

void PushVerb::sayNext(const PushAction& content, const Way& way, const std::string& id, std::ostream& say) const
{
    if (content.hasOutput())
    {
        say << "follow it: updraftctl fleet output --server " << updraft::base::Text::shellQuote(m_p.value("server"))
            << " --command " << id << " --machine " << PushAction::oneMachine(way.target) << " --follow\n";
    }

    content.sayNext(id, { way.target, updraft::base::Time::now(), 0, way.minutes }, say);
}

int PushVerb::pushFirst(const updraft::fleet::BuiltCommand& built, const std::string& secretKey) const
{
    if (!built.command)
    {
        std::cerr << "error: " << built.error << "\n";
        return kUsage;
    }

    return SecondApproval::pushFirst(admin(), *built.command, secretKey, m_p.isSet("dry-run"));
}
