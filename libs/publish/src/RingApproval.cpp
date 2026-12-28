#include "updraft/publish/RingApproval.h"

#include "PolicyView.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/Rights.h"
#include "updraft/model/Policy.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/publish/RingProposal.h"
#include "updraft/publish/RingResult.h"
#include "updraft/publish/WayBack.h"
#include "updraft/rollout/Judge.h"
#include "updraft/rollout/Members.h"

#include <algorithm>
#include <set>

namespace updraft::publish
{

using base::Json;
using rollout::Inventory;
using rollout::Judge;
using rollout::Members;
using rollout::Observation;
using rollout::Plan;
using rollout::Verdict;

std::string RingApproval::reachText(const Members::Reach& r)
{
    return "adds " + r.text() + (r.machines == 1 ? " machine" : " machines");
}

// Machines on the channel that already have something newer: the policy takes them back at once, whatever the ring.
int RingApproval::newerMachines(const rollout::VersionChange& v, const Inventory& inv)
{
    const auto want = base::Version::parse(v.version);

    const auto matches = [&](const Inventory::Machine& m)
    {
        const auto it = m.products.find(v.product);
        const auto have = it == m.products.end() || it->second.channel != v.channel
                              ? std::nullopt
                              : base::Version::parse(it->second.installed);

        return have && want && *have > *want;
    };

    return int(std::ranges::count_if(inv.machines, matches));
}

// Machines of these groups that run the product on another channel: a pin reaches them, and its removal by the last
// ring would send them back to what their own channel says.
int RingApproval::elsewhere(const rollout::VersionChange& v, const std::vector<std::string>& groups,
                            const Inventory& inv)
{
    const auto matches = [&](const Inventory::Machine& m)
    {
        const auto it = m.products.find(v.product);

        return it != m.products.end() && it->second.channel != v.channel && m.in(groups);
    };

    return int(std::ranges::count_if(inv.machines, matches));
}

std::string RingApproval::groupsProblem(const Plan& plan, int ring, const PolicyView& now, const Inventory& inventory)
{
    const rollout::VersionChange& change = *plan.version;

    for (const std::string& group : plan.groupsThrough(ring))
    {
        if (now.pinnedElsewhere(group))
        {
            return "The policy pins host group " + group +
                   " to another version. Remove that pin first (updraftctl policy unpin).";
        }
    }

    const std::vector<std::string>& adds = plan.rings[std::size_t(ring)].target.groups;
    const std::string undone =
        " A pin would give them " + change.version + " now and the last ring would take it away again.";

    if (const int others = elsewhere(change, adds, inventory); others > 0)
    {
        return std::to_string(others) + " machine(s) in " + base::Text::join(adds, ", ") +
               " follow another channel than " + change.channel + "." + undone + " Use a percentage, or another group.";
    }

    if (!adds.empty() && now.overridden(change.channel))
    {
        return "The policy has a platform override on " + change.channel + "." + undone +
               " Use percentages, or clear the override first.";
    }

    return {};
}

std::string RingApproval::percentProblem(const Plan& plan, int ring, const PolicyView& now)
{
    const rollout::VersionChange& change = *plan.version;
    const int before = plan.percentThrough(ring - 1);
    const int after = plan.percentThrough(ring);

    if (ring > 0 && !now.targets())
    {
        return "The policy's " + change.channel + " channel no longer targets " + change.version +
               ": somebody changed it since the last ring.";
    }

    if (now.targets())
    {
        const int pct = now.channel()->rolloutPct;

        if (pct >= before && pct <= after)
        {
            return {};
        }

        return "The policy already has " + change.version + " at " + std::to_string(pct) + "%, not the " +
               std::to_string(before) + "% this plan left it at.";
    }

    if (!now.channel())
    {
        return {};
    }

    // Both of these would move machines outside the ring at once.
    if (now.channel()->version > *base::Version::parse(change.version))
    {
        return "The policy's " + change.channel + " channel is at " + now.channel()->version.toString() +
               ", which is newer: every machine would go back to " + change.version + " at once, not ring by ring.";
    }

    if (now.channel()->rolloutPct < 100)
    {
        return now.channel()->version.toString() + " is still at " + std::to_string(now.channel()->rolloutPct) +
               "% on " + change.channel + ". Finish that rollout first: starting this one would send it to everybody.";
    }

    return {};
}

// Why this ring can't be put into that policy. Beyond the plan's own state, somebody may have edited the policy since.
std::string RingApproval::policyProblem(const Plan& plan, int ring, const std::string& json, const Inventory& inventory)
{
    const rollout::VersionChange& change = *plan.version;
    std::string why;
    const auto policy = Policy::fromJson(json, &why);

    if (!policy)
    {
        return "The policy file is not valid: " + why + ".";
    }

    const PolicyView now(*policy, change);

    if (now.package())
    {
        return change.product + " is an OS package product; those have no staged rollout.";
    }

    if (now.recalled())
    {
        return change.version + " is recalled in the policy. This rollout can't go on.";
    }

    const std::string inTheWay = groupsProblem(plan, ring, now, inventory);

    return inTheWay.empty() ? percentProblem(plan, ring, now) : inTheWay;
}

RingProposal RingApproval::propose(const Plan& p, const Observation& o, const Inventory& inv,
                                   const std::optional<PolicyFile>& policy)
{
    RingProposal out;
    const int ring = Judge::evaluate(p, o).next;

    if (ring < 0)
    {
        out.problem = "Every ring is approved.";
        return out;
    }

    const Members::Reach reach = Members::reachOf(p, ring, inv);

    if (p.command)
    {
        out.machines = Members::added(p, ring, inv);

        const std::size_t n = out.machines.size();

        out.summary = n == 0 ? p.ringName(ring) + " adds no machines right now, so there is no command to approve."
                             : "Sends \"" + p.change() + "\" to " + std::to_string(n) +
                                   (n == 1 ? " machine" : " machines") + " that no earlier ring named.";
        return out;
    }

    const rollout::VersionChange& change = *p.version;

    if (!policy)
    {
        out.problem = "The policy file " + change.policyFile + " can't be read.";
        return out;
    }

    out.problem = policyProblem(p, ring, policy->json, inv);

    const rollout::RingTarget& target = p.rings[std::size_t(ring)].target;
    const std::string what = change.product + " " + change.version;

    out.summary = target.groups.empty()
                      ? "Sets " + what + " on " + change.channel + " to " + std::to_string(target.percent) + "%"
                      : "Pins " + what + " for " + base::Text::join(target.groups, ", ");
    out.summary += " in " + change.policyFile + " (" + reachText(reach) + ").";

    const auto doc = Policy::fromJson(policy->json);
    if (doc && PolicyView(*doc, change).overridden(change.channel))
    {
        out.warnings.push_back(
            "The policy has a platform override on this channel; machines on that platform follow it, not the rings.");
    }

    if (const int n = ring == 0 ? newerMachines(change, inv) : 0; n > 0)
    {
        out.warnings.push_back(std::to_string(n) + " machine(s) on this channel have a newer version and go back to " +
                               change.version + " with the first ring. When the fleet server approves, they keep it.");
    }

    if (const int n = target.everyone() ? elsewhere(change, p.groupsThrough(ring), inv) : 0; n > 0)
    {
        out.warnings.push_back(
            std::to_string(n) +
            " machine(s) in this plan's host groups now follow another channel and go back to its version with this ring.");
    }

    return out;
}

// The document must already carry a good signature, and the next one has to be: a file that somebody else changed is
// never approved over.
std::string RingApproval::mayEdit(const PolicyFile& f, std::string_view secretKey, const Trust& trust, bool byServer)
{
    const std::string mine = fleet::CommandSigner::publicKeyOf(secretKey);
    const base::TimePoint now = base::Time::now();

    if (mine.empty() && !byServer)
    {
        return "That isn't an approval key.";
    }

    const std::string no = byServer ? std::string() : trust.approvalProblem(Right::kPolicy, mine, now);
    if (!no.empty())
    {
        return "Machines would refuse a policy approved with this key: " + no + ".";
    }

    // Whoever approved it last may have gone since; then the publisher approves it once again on purpose (updraftctl
    // policy approve-again).
    const std::string bad = trust.vouched(DocumentKind::Policy, Right::kPolicy, f.json, f.signature, now);

    return bad.empty() ? bad : "The policy file isn't approved by anybody who may (" + bad + "), so it was left alone.";
}

bool RingApproval::approvePolicy(int ring, const PolicyFile& policy, const Inventory& inv, const Request& r,
                                 RingResult* out)
{
    const Plan& plan = out->plan;
    const rollout::VersionChange& change = *plan.version;

    if (out->error = mayEdit(policy, r.secretKey, r.trust, r.byServer); !out->error.empty())
    {
        return false;
    }

    if (out->error = policyProblem(plan, ring, policy.json, inv); !out->error.empty())
    {
        return false;
    }

    const auto before = Policy::fromJson(policy.json);
    const PolicyView now(*before, change);
    const int percent = plan.percentThrough(ring);
    const Json channel = Json().set("product", change.product).set("channel", change.channel).set("rollout", percent);
    PolicyChanges changes;

    changes.add(now.targets() ? Json(channel).set("do", "rollout")
                              : Json(channel).set("do", "promote").set("version", change.version));

    // Host groups are pinned until the last ring, which reaches everyone; a pin left behind would hold back the next
    // version.
    const bool last = plan.rings[std::size_t(ring)].target.everyone();
    for (const std::string& g : plan.groupsThrough(ring))
    {
        const Json pin = Json().set("product", change.product).set("who", "host-group:" + g);
        if (!last)
        {
            changes.add(Json(pin).set("do", "pin").set("version", change.version));
        }
        else if (now.pin(g))
        {
            changes.add(Json(pin).set("do", "unpin"));
        }
    }

    out->changes = changes;

    const auto done = apply(policy, changes, r.byServer ? std::string_view() : r.secretKey, &out->error, nullptr);

    if (!out->error.empty())
    {
        return false;
    }

    out->policy = done;
    return true;
}

// Without a key the changes are only tried out: the server makes them itself.
std::optional<PolicyFile> RingApproval::apply(const PolicyFile& policy, const PolicyChanges& changes,
                                              std::string_view secretKey, std::string* why,
                                              std::vector<std::string>* warnings)
{
    auto editor = PolicyEditor::parse(policy.json);

    if (!editor)
    {
        *why = editor.error().message;

        return std::nullopt;
    }

    if (*why = changes.apply(&*editor, warnings); !why->empty() || secretKey.empty())
    {
        return std::nullopt;
    }

    const auto done = editor->finish(secretKey, why);

    return done ? std::optional(PolicyFile{ done->json, done->signature }) : std::nullopt;
}

void RingApproval::completed(RingResult* r, const PolicyFile& policy)
{
    r->policy = policy;

    rollout::ApprovedRing& ring = r->plan.approvedRings.back();
    ring.policySerial = Json::parse(policy.json).value_or(Json())["serial"].asInt();

    r->plan.note(ring.at, "Approved " + r->plan.ringName(int(r->plan.approvedRings.size()) - 1) + ", policy serial " +
                              std::to_string(ring.policySerial) + ".");
}

fleet::BuiltCommand RingApproval::buildFor(const rollout::CommandChange& change, const fleet::CommandTarget& target,
                                           std::int64_t lastSerial, const Request& r)
{
    using fleet::CommandBuilder;

    return change.command.action == fleet::CommandAction::RunScript
               ? CommandBuilder::buildScript(change.command.script, target, r.localNow, lastSerial,
                                             change.validForMinutes)
               : CommandBuilder::buildPackages(change.command.packages, target, r.localNow, lastSerial,
                                               change.validForMinutes);
}

bool RingApproval::approveCommands(const std::vector<std::string>& machines, const Request& r, RingResult* out)
{
    const rollout::CommandChange& change = *out->plan.command;

    if (std::set(machines.begin(), machines.end()) != std::set(r.seen.begin(), r.seen.end()))
    {
        out->error = "The machines of this ring have changed since they were shown. Look at them again.";
        return false;
    }

    if (fleet::Rights::needsTwo(r.trust, change.command.action))
    {
        out->error =
            "This needs two approvals, and a staged rollout can't wait for a second one yet. Push it to each group with a second approval instead.";
        return false;
    }

    const std::string key = fleet::KeyFingerprint::of(fleet::CommandSigner::publicKeyOf(r.secretKey));
    const std::string account = fleet::Approver::of(r.trust, key).account;

    if (out->error =
            fleet::Rights::approvalProblem(r.trust, change.command.action, key, false, change.command.unusuallyLong());
        !out->error.empty())
    {
        return false;
    }

    std::int64_t serial = r.lastSerial;
    for (std::size_t from = 0; from < machines.size(); from += kMachinesPerCommand)
    {
        fleet::CommandTarget target;

        target.machines.assign(machines.begin() + std::ptrdiff_t(from),
                               machines.begin() +
                                   std::ptrdiff_t(std::min(machines.size(), from + kMachinesPerCommand)));

        auto built = buildFor(change, target, serial, r);

        if (built.command)
        {
            built.command->account = account;
        }

        if (built.command && built.command->inClear())
        {
            built = r.seal ? r.seal(std::move(*built.command))
                           : fleet::BuiltCommand{ std::nullopt, "This script can't be encrypted here." };
        }

        const std::string envelope =
            built.command ? fleet::CommandSigner::sign(*built.command, r.secretKey) : std::string();

        if (envelope.empty())
        {
            out->error = built.command ? "Couldn't approve the command with that key." : built.error;
            return false;
        }

        serial = built.command->serial;
        out->envelopes.push_back(envelope);
        out->plan.approvedRings.back().sends.push_back({ built.command->id, target.machines, false });
    }

    if (out->plan.commandIds().size() <= std::size_t(Plan::kMaxSends))
    {
        return true;
    }

    out->error = "That is more machines than one plan can send commands to.";
    return false;
}

RingResult RingApproval::approve(const Plan& p, const Observation& o, const Inventory& inv,
                                 const std::optional<PolicyFile>& policy, const Request& r)
{
    RingResult out;
    out.plan = p;
    const Verdict verdict = Judge::evaluate(p, o);
    const std::string reason = base::Text::trimmed(r.overrideReason);
    const bool overriding = !verdict.canApprove() && verdict.canOverride() && !reason.empty();

    if (!verdict.canApprove() && !overriding)
    {
        out.error = verdict.next < 0 ? "Every ring is approved."
                                     : verdict.reason + " Going on needs an override with a reason.";
        return out;
    }

    if (reason.size() > 1000)
    {
        out.error = "Keep the reason under 1000 characters.";
        return out;
    }

    rollout::ApprovedRing ring;
    ring.at = o.now;
    ring.mark = p.version ? o.mark : 0;

    if (overriding)
    {
        ring.override = rollout::Override{ reason, verdict.phaseName(), verdict.failures() };
    }

    out.plan.approvedRings.push_back(std::move(ring));

    if (p.version && !policy)
    {
        out.error = "The policy file " + p.version->policyFile + " can't be read.";
        return out;
    }

    const bool ok = p.version ? approvePolicy(verdict.next, *policy, inv, r, &out)
                              : approveCommands(Members::added(p, verdict.next, inv), r, &out);
    if (!ok)
    {
        return out;
    }

    out.plan.halt.reset();

    if (overriding)
    {
        out.plan.note(o.now, "Override while " + verdict.phaseName() + ": " + reason + " [" + verdict.reason + "]");
    }

    if (out.policy)
    {
        completed(&out, PolicyFile(*out.policy));
    }

    if (p.command)
    {
        out.plan.note(o.now, "Approved " + p.ringName(verdict.next) + ", " + std::to_string(out.envelopes.size()) +
                                 " command(s).");
    }

    return out;
}

bool RingApproval::carries(const PolicyFile& policy, const Plan& p)
{
    const auto now = p.version && p.started() ? Policy::fromJson(policy.json) : std::nullopt;

    if (!now)
    {
        return false;
    }

    const PolicyView view(*now, *p.version);
    const int ring = int(p.approvedRings.size()) - 1;
    const int percent = p.percentThrough(ring);

    if (!view.targets() || view.channel()->rolloutPct < percent)
    {
        return false;
    }

    const auto groups = p.groupsThrough(ring);

    const auto matches = [&](const std::string& g)
    {
        return view.pin(g) && !view.pinnedElsewhere(g);
    };

    return percent == 100 || std::ranges::all_of(groups, matches);
}

PolicyChanges RingApproval::recallOf(const PolicyFile& current, const Plan& p)
{
    PolicyChanges out;
    const auto policy = p.version ? Policy::fromJson(current.json) : std::nullopt;

    if (!policy)
    {
        return out;
    }

    const rollout::VersionChange& change = *p.version;
    const PolicyView now(*policy, change);

    for (const std::string& g : p.groupsThrough(int(p.rings.size()) - 1))
    {
        if (now.pin(g) && !now.pinnedElsewhere(g))
        {
            out.add(Json().set("do", "unpin").set("product", change.product).set("who", "host-group:" + g));
        }
    }

    if (!now.recalled())
    {
        out.add(Json().set("do", "recall").set("product", change.product).set("version", change.version));
    }

    return out;
}

std::optional<PolicyFile> RingApproval::recall(const PolicyFile& current, const Plan& p, std::string_view secretKey,
                                               const Trust& trust, std::string* why, std::vector<std::string>* warnings)
{
    if (!p.version)
    {
        *why = "a command can't be recalled";

        return std::nullopt;
    }

    if (*why = mayEdit(current, secretKey, trust, false); !why->empty())
    {
        return std::nullopt;
    }

    if (!Policy::fromJson(current.json, why))
    {
        return std::nullopt;
    }

    PolicyChanges changes = recallOf(current, p);

    // So that it still holds when a fleet server approves the policy again.
    const std::string no =
        WayBack::allow(p.version->product, p.version->version,
                       WayBack::targets(current.json, changes, p.version->product, p.version->version), secretKey,
                       trust, base::Time::now(), &changes);
    const auto done = apply(current, changes, secretKey, why, warnings);

    if (!no.empty() && warnings)
    {
        warnings->push_back("machines that have it stay on it: " + no);
    }

    return done;
}

} // namespace updraft::publish
