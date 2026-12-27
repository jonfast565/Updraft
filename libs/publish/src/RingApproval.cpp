#include "updraft/publish/RingApproval.h"
#include "updraft/publish/WayBack.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/model/Policy.h"
#include "updraft/publish/PolicyEditor.h"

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

namespace
{

// What the policy says today about the plan's product and channel.
class PolicyView
{
public:
    PolicyView(const Policy& policy, const rollout::VersionChange& v)
        : m_product(policy.product(v.product)),
          m_want(*base::Version::parse(v.version)),
          m_package(policy.packages.count(v.product) > 0)
    {
        if (!m_product)
        {
            return;
        }

        const auto it = m_product->channels.find(v.channel);
        if (it != m_product->channels.end())
        {
            m_channel = &it->second;
        }
    }

    bool package() const { return m_package; }

    bool recalled() const { return m_product && m_product->isRecalled(m_want); }

    const ChannelTarget* channel() const { return m_channel; }

    bool targets() const { return m_channel && m_channel->version == m_want; }

    const base::Version* pin(const std::string& group) const
    {
        if (!m_product)
        {
            return nullptr;
        }

        const auto it = m_product->pins.find("host-group:" + group);
        return it == m_product->pins.end() ? nullptr : &it->second;
    }

    bool pinnedElsewhere(const std::string& group) const
    {
        const base::Version* v = pin(group);
        return v && *v != m_want;
    }

    bool overridden(const std::string& channel) const
    {
        return m_product && std::any_of(m_product->platformOverrides.begin(), m_product->platformOverrides.end(),
                                        [&](const auto& o)
                                        {
                                            return o.second.count(channel) > 0;
                                        });
    }

private:
    const ProductPolicy* m_product;
    const ChannelTarget* m_channel = nullptr;
    base::Version m_want;
    bool m_package;
};

std::string reachText(const Members::Reach& r)
{
    return "adds " + r.text() + (r.machines == 1 ? " machine" : " machines");
}

// Machines on the channel that already have something newer: the policy takes them back at once, whatever the ring.
int newerMachines(const rollout::VersionChange& v, const Inventory& inv)
{
    const auto want = base::Version::parse(v.version);
    return int(std::count_if(inv.machines.begin(), inv.machines.end(),
                             [&](const Inventory::Machine& m)
                             {
                                 const auto it = m.products.find(v.product);
                                 const auto have = it == m.products.end() || it->second.channel != v.channel
                                                       ? std::nullopt
                                                       : base::Version::parse(it->second.installed);
                                 return have && want && *have > *want;
                             }));
}

// Machines of these groups that run the product on another channel: a pin reaches them, and its removal by the last ring
// would send them back to what their own channel says.
int elsewhere(const rollout::VersionChange& v, const std::vector<std::string>& groups, const Inventory& inv)
{
    return int(std::count_if(inv.machines.begin(), inv.machines.end(),
                             [&](const Inventory::Machine& m)
                             {
                                 const auto it = m.products.find(v.product);
                                 return it != m.products.end() && it->second.channel != v.channel && m.in(groups);
                             }));
}

} // namespace

std::optional<PolicyFile> PolicyFile::read(const std::string& file, std::string* why)
{
    const auto json = base::Fs::readFile(file, 16 * 1024 * 1024, why),
               sig = base::Fs::readFile(file + ".sig", 4096, why);

    if (json && sig)
    {
        return PolicyFile{ *json, *sig };
    }

    if (why)
    {
        *why = "can't read " + file + (json ? ".sig" : "") + ": a version rollout edits an existing approved policy";
    }

    return std::nullopt;
}

bool PolicyFile::write(const std::string& file, std::string* why) const
{
    using Access = base::Fs::Access;
    return base::Fs::writeFileAtomic(file, json, Access::KeepOrShared, why) &&
           base::Fs::writeFileAtomic(file + ".sig", signature, Access::KeepOrShared, why);
}

// Why this ring can't be put into that policy. Beyond the plan's own state, somebody may have edited the policy since.
std::string RingApproval::policyProblem(const Plan& p, int ring, const std::string& json, const Inventory& inv)
{
    const rollout::VersionChange& v = *p.version;
    std::string why;
    const auto policy = Policy::fromJson(json, &why);

    if (!policy)
    {
        return "The policy file is not valid: " + why + ".";
    }

    const PolicyView now(*policy, v);

    if (now.package())
    {
        return v.product + " is an OS package product; those have no staged rollout.";
    }

    if (now.recalled())
    {
        return v.version + " is recalled in the policy. This rollout can't go on.";
    }

    for (const std::string& g : p.groupsThrough(ring))
    {
        if (now.pinnedElsewhere(g))
        {
            return "The policy pins host group " + g +
                   " to another version. Remove that pin first (updraftctl policy unpin).";
        }
    }

    const std::vector<std::string>& adds = p.rings[std::size_t(ring)].target.groups;
    const std::string undone =
        " A pin would give them " + v.version + " now and the last ring would take it away again.";

    if (const int n = elsewhere(v, adds, inv); n > 0)
    {
        return std::to_string(n) + " machine(s) in " + base::Text::join(adds, ", ") + " follow another channel than " +
               v.channel + "." + undone + " Use a percentage, or another group.";
    }

    if (!adds.empty() && now.overridden(v.channel))
    {
        return "The policy has a platform override on " + v.channel + "." + undone +
               " Use percentages, or clear the override first.";
    }

    const int before = p.percentThrough(ring - 1), after = p.percentThrough(ring);

    if (ring > 0 && !now.targets())
    {
        return "The policy's " + v.channel + " channel no longer targets " + v.version +
               ": somebody changed it since the last ring.";
    }

    if (now.targets())
    {
        const int pct = now.channel()->rolloutPct;

        if (pct >= before && pct <= after)
        {
            return {};
        }

        return "The policy already has " + v.version + " at " + std::to_string(pct) + "%, not the " +
               std::to_string(before) + "% this plan left it at.";
    }

    if (!now.channel())
    {
        return {};
    }

    // Both of these would move machines outside the ring at once.
    if (now.channel()->version > *base::Version::parse(v.version))
    {
        return "The policy's " + v.channel + " channel is at " + now.channel()->version.toString() +
               ", which is newer: every machine would go back to " + v.version + " at once, not ring by ring.";
    }

    if (now.channel()->rolloutPct < 100)
    {
        return now.channel()->version.toString() + " is still at " + std::to_string(now.channel()->rolloutPct) +
               "% on " + v.channel + ". Finish that rollout first: starting this one would send it to everybody.";
    }

    return {};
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

    const rollout::VersionChange& v = *p.version;

    if (!policy)
    {
        out.problem = "The policy file " + v.policyFile + " can't be read.";
        return out;
    }

    out.problem = policyProblem(p, ring, policy->json, inv);
    const rollout::RingTarget& t = p.rings[std::size_t(ring)].target;
    const std::string what = v.product + " " + v.version;
    out.summary = t.groups.empty() ? "Sets " + what + " on " + v.channel + " to " + std::to_string(t.percent) + "%"
                                   : "Pins " + what + " for " + base::Text::join(t.groups, ", ");
    out.summary += " in " + v.policyFile + " (" + reachText(reach) + ").";

    const auto doc = Policy::fromJson(policy->json);
    if (doc && PolicyView(*doc, v).overridden(v.channel))
    {
        out.warnings.push_back(
            "The policy has a platform override on this channel; machines on that platform follow it, not the rings.");
    }

    if (const int n = ring == 0 ? newerMachines(v, inv) : 0; n > 0)
    {
        out.warnings.push_back(std::to_string(n) + " machine(s) on this channel have a newer version and go back to " +
                               v.version + " with the first ring. When the fleet server approves, they keep it.");
    }

    if (const int n = t.everyone() ? elsewhere(v, p.groupsThrough(ring), inv) : 0; n > 0)
    {
        out.warnings.push_back(
            std::to_string(n) +
            " machine(s) in this plan's host groups now follow another channel and go back to its version with this ring.");
    }

    return out;
}

// The document must already carry a good signature, and the next one has to be: a file that somebody else changed is never approved over.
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

    // Whoever approved it last may have gone since; then the publisher approves it once again on purpose (updraftctl policy approve-again).
    const std::string bad = trust.vouched(DocumentKind::Policy, Right::kPolicy, f.json, f.signature, now);
    return bad.empty() ? bad : "The policy file isn't approved by anybody who may (" + bad + "), so it was left alone.";
}

bool RingApproval::approvePolicy(int ring, const PolicyFile& policy, const Inventory& inv, const Request& r,
                                 RingResult* out)
{
    const Plan& p = out->plan;
    const rollout::VersionChange& v = *p.version;

    if (out->error = mayEdit(policy, r.secretKey, r.trust, r.byServer); !out->error.empty())
    {
        return false;
    }

    if (out->error = policyProblem(p, ring, policy.json, inv); !out->error.empty())
    {
        return false;
    }

    const auto before = Policy::fromJson(policy.json);
    const PolicyView now(*before, v);
    const int percent = p.percentThrough(ring);
    const Json channel = Json().set("product", v.product).set("channel", v.channel).set("rollout", percent);
    PolicyChanges changes;
    changes.add(now.targets() ? Json(channel).set("do", "rollout")
                              : Json(channel).set("do", "promote").set("version", v.version));

    // Host groups are pinned until the last ring, which reaches everyone; a pin left behind would hold back the next version.
    const bool last = p.rings[std::size_t(ring)].target.everyone();
    for (const std::string& g : p.groupsThrough(ring))
    {
        const Json pin = Json().set("product", v.product).set("who", "host-group:" + g);
        if (!last)
        {
            changes.add(Json(pin).set("do", "pin").set("version", v.version));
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

bool RingApproval::approveCommands(const std::vector<std::string>& machines, const Request& r, RingResult* out)
{
    using fleet::CommandBuilder;
    const rollout::CommandChange& c = *out->plan.command;

    if (std::set(machines.begin(), machines.end()) != std::set(r.seen.begin(), r.seen.end()))
    {
        out->error = "The machines of this ring have changed since they were shown. Look at them again.";
        return false;
    }

    if (fleet::Rights::needsTwo(r.trust, c.command.action))
    {
        out->error =
            "This needs two approvals, and a staged rollout can't wait for a second one yet. Push it to each group with a second approval instead.";
        return false;
    }

    const std::string key = fleet::KeyFingerprint::of(fleet::CommandSigner::publicKeyOf(r.secretKey)),
                      account = fleet::Approver::of(r.trust, key).account;

    if (out->error = fleet::Rights::approvalProblem(r.trust, c.command.action, key, false, c.command.unusuallyLong());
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
        auto built =
            c.command.action == fleet::CommandAction::RunScript
                ? CommandBuilder::buildScript(c.command.script, target, r.localNow, serial, c.validForMinutes)
                : CommandBuilder::buildPackages(c.command.packages, target, r.localNow, serial, c.validForMinutes);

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
    const Verdict v = Judge::evaluate(p, o);
    const std::string reason = base::Text::trimmed(r.overrideReason);
    const bool overriding = !v.canApprove() && v.canOverride() && !reason.empty();

    if (!v.canApprove() && !overriding)
    {
        out.error = v.next < 0 ? "Every ring is approved." : v.reason + " Going on needs an override with a reason.";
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
        ring.override = rollout::Override{ reason, v.phaseName(), v.failures() };
    }

    out.plan.approvedRings.push_back(std::move(ring));

    if (p.version && !policy)
    {
        out.error = "The policy file " + p.version->policyFile + " can't be read.";
        return out;
    }

    const bool ok = p.version ? approvePolicy(v.next, *policy, inv, r, &out)
                              : approveCommands(Members::added(p, v.next, inv), r, &out);
    if (!ok)
    {
        return out;
    }

    out.plan.halt.reset();

    if (overriding)
    {
        out.plan.note(o.now, "Override while " + v.phaseName() + ": " + reason + " [" + v.reason + "]");
    }

    if (out.policy)
    {
        completed(&out, PolicyFile(*out.policy));
    }

    if (p.command)
    {
        out.plan.note(o.now,
                      "Approved " + p.ringName(v.next) + ", " + std::to_string(out.envelopes.size()) + " command(s).");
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
    const int ring = int(p.approvedRings.size()) - 1, percent = p.percentThrough(ring);

    if (!view.targets() || view.channel()->rolloutPct < percent)
    {
        return false;
    }

    const auto groups = p.groupsThrough(ring);
    return percent == 100 || std::all_of(groups.begin(), groups.end(),
                                         [&](const std::string& g)
                                         {
                                             return view.pin(g) && !view.pinnedElsewhere(g);
                                         });
}

PolicyChanges RingApproval::recallOf(const PolicyFile& current, const Plan& p)
{
    PolicyChanges out;
    const auto policy = p.version ? Policy::fromJson(current.json) : std::nullopt;

    if (!policy)
    {
        return out;
    }

    const rollout::VersionChange& v = *p.version;
    const PolicyView now(*policy, v);

    for (const std::string& g : p.groupsThrough(int(p.rings.size()) - 1))
    {
        if (now.pin(g) && !now.pinnedElsewhere(g))
        {
            out.add(Json().set("do", "unpin").set("product", v.product).set("who", "host-group:" + g));
        }
    }

    if (!now.recalled())
    {
        out.add(Json().set("do", "recall").set("product", v.product).set("version", v.version));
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
