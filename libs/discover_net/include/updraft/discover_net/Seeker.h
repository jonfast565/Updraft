// +--------------------------------------------------------------------------------------------------+
// | File:        Seeker.h                                                                            |
// | Description: Asks everybody on this computer's networks and waits for answers; the caller's      |
// |              thread waits with it.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/discover/Answer.h"
#include "updraft/discover/Question.h"
#include "updraft/discover_net/Export.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <vector>

namespace updraft::discover
{

// Asks everybody on this computer's networks and waits for answers; the caller's thread waits with it. What comes back
// is whole and to this question, and no more: whether it is from the right fleet is for the caller to check.
class UPDRAFT_DISCOVER_NET_EXPORT Seeker
{
public:
    struct Options
    {
        std::uint16_t port = Question::kPort;
        std::chrono::milliseconds wait{ 2500 };
        bool onlySelf = false; // tests: nobody but this computer is asked
    };

    using Enough = std::function<bool(const Answer&)>;
    using Stop = std::function<bool()>;
    // ask() of whoever does it: tests put somebody else there.
    using Ask = std::function<std::vector<Answer>(const Question& question, const Enough& enough, const Stop& stop)>;

    explicit Seeker(Options options)
        : m_options(options)
    {}

    Seeker()
        : Seeker(Options())
    {}

    // `enough`: true ends the search at once with what there is. `stop`: the same, asked several times a second.
    std::vector<Answer> ask(const Question& question, const Enough& enough = {}, const Stop& stop = {}) const;

    static std::vector<Answer> askAll(const Question& question, const Enough& enough, const Stop& stop)
    {
        return Seeker().ask(question, enough, stop);
    }

private:
    Options m_options;
};

} // namespace updraft::discover
