#include "RolloutVerbs.h"

#include "FleetCommand.h"
#include "NamedMachines.h"
#include "PackagesOption.h"
#include "Question.h"
#include "SealedCommand.h"
#include "TrustOption.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/publish/RingApproval.h"
#include "updraft/publish/RingResult.h"
#include "updraft/rollout/Evidence.h"
#include "updraft/rollout/Judge.h"
#include "updraft/rollout/Members.h"
#include "updraft/rollout/PlanCodec.h"

#include <iostream>

using namespace updraft;

int RolloutVerbs::create()
{
    rollout::Plan p;
    p.id = rollout::Plan::newId();
    p.created = base::Time::now();
    p.server = rollout::Plan::canonicalServer(m_p.value("server"));

    if (p.server.empty())
    {
        return usage("create needs --server URL: the fleet server whose reports the rollout is judged by");
    }

    std::string why;
    if (!change(&p, &why) || !rings(&p, &why))
    {
        return usage(why);
    }

    p.name = m_p.isSet("name") ? m_p.value("name") : p.change();
    return saveNew(&p, "created");
}

int RolloutVerbs::edit()
{
    std::string why;
    auto p = plan(&why);

    if (!p)
    {
        return fail(why);
    }

    if (p->started())
    {
        return fail("a ring of this rollout is already approved, so its plan can't be changed");
    }

    if ((changes() && !change(&*p, &why)) || (m_p.isSet("ring") && !rings(&*p, &why)))
    {
        return usage(why);
    }

    if (m_p.isSet("name"))
    {
        p->name = m_p.value("name");
    }

    return saveNew(&*p, "changed");
}

int RolloutVerbs::list()
{
    const auto all = m_store.list();

    if (all.empty())
    {
        std::cout << "no rollouts in " << m_store.dir() << "\n";
    }

    for (const auto& e : all)
    {
        if (!e.plan)
        {
            std::cerr << e.file << ": refused: " << e.error << "\n";
            continue;
        }

        const rollout::Plan& p = *e.plan;
        const std::string state = p.finished ? "done" : p.halt ? "halted" : p.started() ? "started" : "not started";
        std::cout << p.id << "  " << padded(state, 11) << "  " << p.approvedRings.size() << "/" << p.rings.size()
                  << " rings approved  " << p.name << "\n";
    }

    return kOk;
}

int RolloutVerbs::show()
{
    std::string why;
    auto p = plan(&why);

    if (!p || !observe(*p, &why))
    {
        return fail(why);
    }

    if (rollout::Judge::record(&*p, m_seen) && !m_store.save(&*p, &why))
    {
        return fail(why);
    }

    const rollout::Verdict v = rollout::Judge::evaluate(*p, m_seen);

    if (m_p.isSet("json"))
    {
        std::cout << json(*p, v).dump(2) << "\n";
    }
    else
    {
        print(*p, v);
    }

    return v.phase == rollout::Phase::Halted ? kHalted : kOk;
}

int RolloutVerbs::advance()
{
    std::string why;
    auto p = plan(&why);

    if (!p || !observe(*p, &why))
    {
        return fail(why);
    }

    if (rollout::Judge::record(&*p, m_seen) && !m_store.save(&*p, &why))
    {
        return fail(why);
    }

    std::optional<publish::PolicyFile> policy;

    if (p->version && !(policy = publish::PolicyFile::read(p->version->policyFile, &why)))
    {
        return fail(why);
    }

    const auto proposal = publish::RingApproval::propose(*p, m_seen, m_inventory, policy);
    std::cout << proposal.summary << "\n";

    for (const std::string& w : proposal.warnings)
    {
        std::cerr << "warning: " << w << "\n";
    }

    if (!proposal.problem.empty())
    {
        return fail(proposal.problem);
    }

    const rollout::Verdict v = rollout::Judge::evaluate(*p, m_seen);
    const bool allowed = v.canApprove() || (v.canOverride() && !base::Text::trimmed(m_p.value("override")).empty());
    if (!allowed)
    {
        std::cerr << "error: " << v.reason
                  << " Going on needs --override \"REASON\"; the reason is recorded in the plan.\n";
        return v.phase == rollout::Phase::Halted ? kHalted : kFail;
    }

    if (m_p.isSet("dry-run"))
    {
        std::cout << "dry run: nothing was approved\n";
        return kOk;
    }

    if (!proposal.machines.empty())
    {
        NamedMachines::read(m_p, { p->server, m_token }).show(proposal.machines);

        if (!Question::yes("Approve it for them?"))
        {
            return fail("not approved");
        }
    }

    return approveRing(*p, policy, proposal.machines);
}

int RolloutVerbs::recall()
{
    std::string why;
    auto p = plan(&why);

    if (!p)
    {
        return fail(why);
    }

    if (!p->version)
    {
        return fail("a command can't be recalled");
    }

    const auto key = keys::ApprovalKey::find(m_p.value("key"));

    if (!key.ok())
    {
        return usage(key.error);
    }

    const auto trust = trustFor(*p, &why);

    if (!trust)
    {
        return fail(why);
    }

    const auto policy = publish::PolicyFile::read(p->version->policyFile, &why);
    std::vector<std::string> warnings;

    const auto done =
        policy ? publish::RingApproval::recall(*policy, *p, key.key, *trust, &why, &warnings) : std::nullopt;
    if (!done || !done->write(p->version->policyFile, &why))
    {
        return fail(why);
    }

    for (const std::string& w : warnings)
    {
        std::cerr << "note: " << w << "\n";
    }

    p->note(base::Time::now(), "Recalled " + p->version->product + " " + p->version->version + " in the policy.");

    if (!m_store.save(&*p, &why))
    {
        std::cerr << "warning: the plan's record was not updated: " << why << "\n";
    }

    std::cout << "recalled in " << p->version->policyFile
              << " (+ .sig); publish both files, then machines on it go back at their next check\n";
    return kOk;
}

int RolloutVerbs::remove()
{
    std::string why;
    if (m_p.positional().size() != 2 || !m_store.remove(m_p.positional()[1], &why))
    {
        return fail(why.empty() ? "delete needs a plan id" : why);
    }

    std::cout << "deleted the plan; rings that were approved stay approved\n";
    return kOk;
}

bool RolloutVerbs::change(rollout::Plan* p, std::string* why) const
{
    const bool script = m_p.isSet("script");
    const bool packages = PackagesOption::given(m_p);
    const bool version =
        m_p.isSet("product") || m_p.isSet("version") || m_p.isSet("policy-file") || m_p.isSet("channel");

    if (int(script) + int(packages) + int(version) != 1)
    {
        *why =
            "say what to roll out: --product P --version V --policy-file FILE, or --script FILE, or one of --install, --remove, --update, --upgrade, --system-update and --refresh";
        return false;
    }

    if (version)
    {
        versionChange(p);
        return true;
    }

    rollout::CommandChange c;

    if (m_p.isSet("valid-for"))
    {
        c.validForMinutes = std::atoi(m_p.value("valid-for").c_str());
    }

    if (script ? !readScript(&c.command, why) : !readPackages(&c.command, why))
    {
        return false;
    }

    p->version.reset();
    p->command = std::move(c);
    return true;
}

void RolloutVerbs::versionChange(rollout::Plan* p) const
{
    rollout::VersionChange v = p->version.value_or(rollout::VersionChange{});

    if (m_p.isSet("product"))
    {
        v.product = m_p.value("product");
    }

    const auto parsed = base::Version::parse(m_p.value("version"));
    if (m_p.isSet("version"))
    {
        v.version = parsed ? parsed->toString() : m_p.value("version");
    }

    if (m_p.isSet("channel"))
    {
        v.channel = m_p.value("channel");
    }

    if (m_p.isSet("policy-file"))
    {
        v.policyFile = base::Fs::absolutePath(m_p.value("policy-file"));
    }

    p->command.reset();
    p->version = std::move(v);
}

bool RolloutVerbs::rings(rollout::Plan* p, std::string* why) const
{
    std::vector<std::string> specs = m_p.values("ring");

    if (specs.empty())
    {
        specs = { "5%", "25%", "everyone" };
    }

    p->rings.clear();

    for (const std::string& s : specs)
    {
        const auto r = rollout::PlanCodec::ringFromText(s, why);

        if (!r)
        {
            return false;
        }

        p->rings.push_back(*r);
    }

    return true;
}

int RolloutVerbs::saveNew(rollout::Plan* p, const char* what)
{
    std::string why = p->problem();

    if (!why.empty())
    {
        return usage(why);
    }

    if (!m_store.save(p, &why))
    {
        return usage(why);
    }

    std::cout << what << " " << p->id << "  " << p->name << "\n";

    if (FleetCommand::tokenFor(p->server, m_token).empty())
    {
        std::cerr << "note: not signed in, so the fleet was not checked (updraftctl fleet login)\n";
        return kOk;
    }

    if (!observe(*p, &why))
    {
        std::cerr << "warning: could not check the fleet: " << why << "\n";
        return kOk;
    }

    for (int i = 0; i < int(p->rings.size()); ++i)
    {
        std::cout << "  " << padded(p->ringName(i), 28) << "  adds "
                  << rollout::Members::reachOf(*p, i, m_inventory).text() << " machine(s)\n";
    }

    for (const std::string& w : rollout::Members::warnings(*p, m_inventory))
    {
        std::cerr << "warning: " << w << "\n";
    }

    std::cout << "nothing is approved yet: updraftctl fleet rollout advance " << p->id << " --key FILE\n";
    return kOk;
}

std::optional<rollout::Plan> RolloutVerbs::plan(std::string* why) const
{
    if (m_p.positional().size() == 2)
    {
        return m_store.load(m_p.positional()[1], why);
    }

    *why = "name the plan (updraftctl fleet rollout list)";
    return std::nullopt;
}

bool RolloutVerbs::observe(const rollout::Plan& p, std::string* why)
{
    if (m_p.isSet("server") && rollout::Plan::canonicalServer(m_p.value("server")) != p.server)
    {
        *why = "this rollout belongs to " + p.server;
        return false;
    }

    const auto machines =
        FleetCommand::call(p.server, FleetCommand::tokenFor(p.server, m_token), "GET", "/admin/machines", {}, why);
    const auto results = machines ? FleetCommand::call(p.server, FleetCommand::tokenFor(p.server, m_token), "GET",
                                                       rollout::Evidence::path(p), {}, why)
                                  : std::nullopt;

    if (!results)
    {
        return false;
    }

    m_inventory = rollout::Inventory::fromJson((*machines)["machines"]);
    const auto seen = rollout::Evidence::read(p, *results, m_inventory, why);

    if (seen)
    {
        m_seen = *seen;
    }

    return seen.has_value();
}

int RolloutVerbs::approveRing(const rollout::Plan& p, const std::optional<publish::PolicyFile>& policy,
                              const std::vector<std::string>& seen)
{
    const auto key = keys::ApprovalKey::find(m_p.value("key"));

    if (!key.ok())
    {
        return usage(key.error);
    }

    std::string why;
    const auto commands = p.command ? FleetCommand::call(p.server, FleetCommand::tokenFor(p.server, m_token), "GET",
                                                         "/admin/commands", {}, &why)
                                    : std::optional<base::Json>(base::Json());

    if (!commands)
    {
        return fail(why);
    }

    const auto trust = trustFor(p, &why);

    if (!trust)
    {
        return fail(why);
    }

    const std::int64_t ceiling = fleet::CommandVerifier::highestAllowedSerial(base::Time::now());
    publish::RingApproval::Request r
    {
        key.key,
        m_p.value("override"),
        fleet::CommandBuilder::highestSerial((*commands)["commands"], TrustOption::accountOf(*trust, key.key), ceiling),
        base::Time::now(),
        *trust,
        false,
        seen,
        [&](fleet::Command c)
        {
            std::string no;
            const auto s = SealedCommand::prepare(m_p, { p.server, m_token }, &no);
            return s ? s->seal({ std::move(c), {} }, key.key, *trust, false) : fleet::BuiltCommand{ std::nullopt, no };
        }
    };

    publish::RingResult done = publish::RingApproval::approve(p, m_seen, m_inventory, policy, r);

    if (!done.ok())
    {
        return fail(done.error);
    }

    if (done.policy && !done.policy->write(p.version->policyFile, &why))
    {
        return fail(why);
    }

    if (!m_store.save(&done.plan, &why))
    {
        return fail("the ring was approved but the plan was not saved: " + why);
    }

    std::cout << "approved " << done.plan.ringName(int(done.plan.approvedRings.size()) - 1) << "\n";

    if (done.policy)
    {
        std::cout << "policy serial " << done.plan.approvedRings.back().policySerial << " written to "
                  << p.version->policyFile << " (+ .sig)\n"
                  << "publish both files where your agents read the policy; until then no machine sees this ring\n";
        return kOk;
    }

    return send(&done.plan, done.envelopes);
}

int RolloutVerbs::send(rollout::Plan* p, const std::vector<std::string>& envelopes)
{
    std::vector<std::string> ids;
    std::vector<std::string> lost;

    for (const rollout::Send& s : p->approvedRings.back().sends)
    {
        ids.push_back(s.command);
    }

    std::string firstError;

    for (std::size_t i = 0; i < envelopes.size(); ++i)
    {
        std::string why;
        bool refused = false;

        if (FleetCommand::call(p->server, FleetCommand::tokenFor(p->server, m_token), "POST", "/admin/commands",
                               envelopes[i], &why, &refused))
        {
            p->confirm(ids[i]);
            std::cout << "queued " << ids[i] << "\n";
            continue;
        }

        if (firstError.empty())
        {
            firstError = why;
        }

        if (refused)
        {
            lost.push_back(ids[i]);
        }
    }

    rollout::Judge::forgetSends(p, lost, m_seen.now);

    std::string why;
    if (!m_store.save(p, &why))
    {
        return fail(why);
    }

    return firstError.empty() ? kOk : fail(firstError);
}

void RolloutVerbs::print(const rollout::Plan& p, const rollout::Verdict& v) const
{
    std::cout << p.name << "\n  " << p.change() << "\n  " << v.phaseText() << ": " << v.reason << "\n\n";
    std::cout << "  " << padded("ring", 28) << padded("state", 12) << padded("healthy", 9) << padded("failed", 8)
              << padded("refused", 9) << padded("waiting", 9) << "soak left\n";

    for (int i = 0; i < int(p.rings.size()); ++i)
    {
        const rollout::RingState& s = v.rings[std::size_t(i)];
        const bool open = i <= v.current;
        const auto n = [&](int count)
        {
            return open ? std::to_string(count) : std::string("-");
        };

        std::cout << "  " << padded(p.ringName(i), 28) << padded(s.stateText(), 12) << padded(n(s.healthy), 9)
                  << padded(n(s.failed), 8) << padded(n(s.refused), 9) << padded(open ? waiting(s) : "-", 9)
                  << (s.state == rollout::RingState::State::Soaking ? rollout::Judge::duration(s.left) : "") << "\n";
    }

    if (m_seen.already)
    {
        std::cout << "\n  " << m_seen.already
                  << " machine(s) already have this version without a report of installing it: not counted\n";
    }

    if (v.phase == rollout::Phase::Halted)
    {
        std::cout << "\n  " << rollout::Judge::haltNote(p)
                  << (p.version ? "\n  updraftctl fleet rollout recall " + p.id + " --key FILE" : "") << "\n";
    }

    if (v.next >= 0)
    {
        std::cout << "\n  a ring advances only when someone approves it: updraftctl fleet rollout advance " << p.id
                  << " --key FILE" << (v.canApprove() ? "" : " --override \"REASON\"") << "\n";
    }

    if (!p.events.empty())
    {
        std::cout << "\n";
    }

    for (const rollout::Event& e : p.events)
    {
        std::cout << "  " << base::Time::toIso(e.at) << "  " << e.text << "\n";
    }
}

base::Json RolloutVerbs::json(const rollout::Plan& p, const rollout::Verdict& v)
{
    base::Json rings = base::Json::Array{};

    for (int i = 0; i < int(p.rings.size()); ++i)
    {
        const rollout::RingState& s = v.rings[std::size_t(i)];
        base::Json o;
        o.set("ring", i + 1)
            .set("target", p.rings[std::size_t(i)].target.text())
            .set("state", s.stateText())
            .set("healthy", s.healthy)
            .set("failed", s.failed)
            .set("refused", s.refused)
            .set("waiting", s.waitingKnown || s.waiting ? base::Json(s.waiting) : base::Json())
            .set("waiting_exact", s.waitingKnown && !s.waitingEstimate);
        rings.push(std::move(o));
    }

    base::Json o;
    return o.set("id", p.id)
        .set("name", p.name)
        .set("phase", v.phaseName())
        .set("reason", v.reason)
        .set("next", v.next < 0 ? base::Json() : base::Json(v.next + 1))
        .set("can_sign", v.canApprove())
        .set("soak_left_s", std::int64_t(v.left.count()))
        .set("rings", std::move(rings));
}
