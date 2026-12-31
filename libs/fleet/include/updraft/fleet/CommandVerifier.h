// +--------------------------------------------------------------------------------------------------+
// | File:        CommandVerifier.h                                                                   |
// | Description: Checks a command an agent received: approvals, rights, expiry, serial and target.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/VerifiedCommand.h"

namespace updraft::fleet
{

class UPDRAFT_FLEET_EXPORT CommandVerifier
{
public:
    // A serial further ahead of the clock than this is refused: an account could otherwise use up all its serials for
    // good.
    static constexpr std::chrono::hours kMaxSerialLead{ 24 };
    static std::int64_t highestAllowedSerial(base::TimePoint now);

    // Order matters: size, signatures over the raw bytes, then parse, then expiry, replay and target, then what each
    // account may sign and whether two are needed.
    static VerifiedCommand verify(std::string_view envelope, const Trust& trust, const CommandContext& ctx);

private:
    static VerifiedCommand refuse(std::string why, std::string code = {});
    static VerifiedCommand someoneElses();
    static std::string policyError(const Command& c, const CommandContext& ctx);
    static std::vector<Approver> namedKeys(const CommandEnvelope& env, const Trust& trust);
    static Approver approverOf(const Account& a, const CommandEnvelope& env);
    static VerifiedCommand authorize(const Command& c, const CommandEnvelope& env, const Trust& trust,
                                     const std::vector<const Account*>& approvers, const std::string& machineId);
};

} // namespace updraft::fleet
