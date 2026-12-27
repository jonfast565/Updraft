// +--------------------------------------------------------------------------------------------------+
// | File:        PlanCodec.h                                                                         |
// | Description: The plan file.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Export.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rollout/Ring.h"

#include <optional>
#include <string>

namespace updraft::rollout
{

// The plan file. Reading takes the whole document or refuses it with a reason: unknown keys, wrong types and records
// that contradict each other included.
class UPDRAFT_ROLLOUT_EXPORT PlanCodec
{
public:
    static constexpr int kFormat = 1;
    static constexpr std::size_t kMaxBytes = 16 * 1024 * 1024;
    static std::string encode(const Plan& p);
    static std::optional<Plan> decode(std::string_view text, std::string* why = nullptr);
    // "5%,soak=4h,max-failures=10%,min-results=3", "everyone", "group:lab+qa,soak=30m": one ring on a command line.
    static std::optional<Ring> ringFromText(std::string_view text, std::string* why = nullptr);
    static std::string ringToText(const Ring& r); // the same form, every part written out

private:
    static std::optional<int> minutesOf(std::string s);
    static std::optional<int> numberOf(std::string s, bool percent);
    static bool ringOption(const std::string& part, Ring* r);
    static bool ringTarget(const std::string& s, RingTarget* t);
};

} // namespace updraft::rollout
