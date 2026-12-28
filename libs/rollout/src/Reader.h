// +--------------------------------------------------------------------------------------------------+
// | File:        Reader.h                                                                            |
// | Description: Reads one plan document.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rollout/ApprovedRing.h"
#include "updraft/rollout/Plan.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <set>

namespace updraft::rollout
{

// Reads one plan document. The first thing that is wrong ends it, with its place in the reason.
class Reader
{
public:
    std::string why;

    bool plan(const base::Json& o, Plan* p);

private:
    static constexpr std::int64_t kMaxInt = std::int64_t(1) << 53;

    bool fail(std::string reason)
    {
        if (why.empty())
        {
            why = std::move(reason);
        }

        return false;
    }

    bool keys(const base::Json& o, const std::string& what, std::initializer_list<std::string_view> known);

    bool text(const base::Json& o, const char* key, std::size_t max, std::string* out);

    template <typename Int>
    bool whole(const base::Json& o, const char* key, std::int64_t min, std::int64_t max, Int* out)
    {
        const auto one = o[key].integer();

        if (!one || *one < min || *one > max)
        {
            return fail(std::string(key) + ": expected a whole number from " + std::to_string(min) + " to " +
                        std::to_string(max));
        }

        *out = Int(*one);

        return true;
    }

    bool time(const base::Json& o, const char* key, base::TimePoint* out);

    bool names(const base::Json& v, const std::string& what, std::size_t max, std::vector<std::string>* out);

    static bool validId(const std::string& id)
    {
        const auto hex = [](char c)
        {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        };

        return id.size() == 24 && id.rfind("rollout-", 0) == 0 && std::all_of(id.begin() + 8, id.end(), hex);
    }

    bool change(const base::Json& o, Plan* p);

    // The command's own codec checks the script or packages: the same rules the agents apply.
    bool command(const base::Json& o, fleet::Command* out);

    bool rings(const base::Json& v, Plan* p);

    bool approvedRings(const base::Json& v, Plan* p);

    bool versionRecord(const base::Json& o, const Plan& p, ApprovedRing* r);

    // A machine is in one ring and one command only: naming it twice would run the script twice.
    bool commandRecord(const base::Json& record, ApprovedRing* ring, std::set<std::string>* machines,
                       std::set<std::string>* commands);
    bool sendRecord(const base::Json& record, Send* send, std::set<std::string>* machines,
                    std::set<std::string>* commands);

    static bool plain(const std::string& s)
    {
        const auto matches = [](char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.';
        };

        return s.size() <= 64 && std::ranges::all_of(s, matches);
    }

    bool overrideRecord(const base::Json& o, std::size_t ring, ApprovedRing* r);

    bool halt(const base::Json& o, Plan* p);

    bool finished(const base::Json& o, Plan* p);

    bool events(const base::Json& v, Plan* p);
};

} // namespace updraft::rollout
