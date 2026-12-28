// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutVerbs.h                                                                      |
// | Description: The updraftctl commands for staged rollouts: plans, their progress, halting and     |
// |              recalling a version.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackagesOption.h"
#include "ScriptOption.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/publish/PlanStore.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/rollout/Inventory.h"
#include "updraft/rollout/Observation.h"
#include "updraft/rollout/RingState.h"
#include "updraft/rollout/Verdict.h"

#include <iostream>

using namespace updraft;

class RolloutVerbs
{
public:
    static constexpr int kOk = 0;
    static constexpr int kUsage = 2;

private:
    static constexpr int kFail = 1;
    static constexpr int kHalted = 3;

    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    static int usage(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    static std::string padded(std::string s, std::size_t width)
    {
        return s.size() < width ? s + std::string(width - s.size(), ' ') : s;
    }

public:
    explicit RolloutVerbs(const base::CommandLine& p)
        : m_p(p),
          m_store(p.isSet("dir") ? base::Fs::absolutePath(p.value("dir")) : publish::PlanStore::defaultDir()),
          m_token(p.value("token-file"))
    {}

    int create();

    int edit();

    int list();

    int show();

    int advance();

    // The version's recall and the plan's pins out, in one signed policy edit.
    int recall();

    int remove();

private:
    bool changes() const
    {
        return m_p.isSet("product") || m_p.isSet("version") || m_p.isSet("channel") || m_p.isSet("policy-file") ||
               m_p.isSet("script") || PackagesOption::given(m_p);
    }

    bool change(rollout::Plan* p, std::string* why) const;

    void versionChange(rollout::Plan* p) const;

    bool readScript(fleet::Command* c, std::string* why) const
    {
        c->action = fleet::CommandAction::RunScript;
        return ScriptOption::read(m_p, &c->script, why);
    }

    bool readPackages(fleet::Command* c, std::string* why) const
    {
        c->action = fleet::CommandAction::Packages;
        return PackagesOption::read(m_p, &c->packages, why);
    }

    bool rings(rollout::Plan* p, std::string* why) const;

    int saveNew(rollout::Plan* p, const char* what);

    std::optional<rollout::Plan> plan(std::string* why) const;

    // The fleet as it is now: the machines, and what they reported about this plan. The plan's own server only.
    bool observe(const rollout::Plan& p, std::string* why);

    // Beside the policy the plan edits, or what the plan's server hands out.
    std::optional<Trust> trustFor(const rollout::Plan& p, std::string* why) const
    {
        const bool local = p.version && base::Fs::existsAny(TrustFile::beside(p.version->policyFile));

        return TrustOption::find(
            m_p, local ? TrustOption::beside(p.version->policyFile) : TrustOption::fromServer(p.server), why);
    }

    int approveRing(const rollout::Plan& p, const std::optional<publish::PolicyFile>& policy,
                    const std::vector<std::string>& seen);

    // The plan already lists these commands. One the server refuses is taken out again; one without an answer stays,
    // and the next look at the plan finds out whether it arrived.
    int send(rollout::Plan* p, const std::vector<std::string>& envelopes);

    static std::string waiting(const rollout::RingState& s)
    {
        return s.waitingKnown ? (s.waitingEstimate ? "~" : "") + std::to_string(s.waiting)
               : s.waiting    ? std::to_string(s.waiting) + "+"
                              : "?";
    }

    void print(const rollout::Plan& p, const rollout::Verdict& v) const;

    static base::Json json(const rollout::Plan& p, const rollout::Verdict& v);

    const base::CommandLine& m_p;
    publish::PlanStore m_store;
    std::string m_token;
    rollout::Inventory m_inventory;
    rollout::Observation m_seen;
};
