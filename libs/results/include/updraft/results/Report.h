// +--------------------------------------------------------------------------------------------------+
// | File:        Report.h                                                                            |
// | Description: What a push, or several, or a staged rollout came to on every machine it was for.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/results/Push.h"
#include "updraft/results/RingCount.h"
#include "updraft/results/Row.h"
#include "updraft/results/Sources.h"
#include "updraft/results/Summary.h"

#include <string>
#include <vector>

namespace updraft::results
{

// What a push, or several, or a staged rollout came to on every machine it was for. Reads untrusted answers: a field of
// the wrong type is as good as absent, and unknown is never a success.
class UPDRAFT_RESULTS_EXPORT Report
{
public:
    std::vector<Push> pushes;
    std::vector<Row> rows; // by ring, then name
    std::vector<RingCount> rings;
    std::string title;
    std::string rolloutProblem; // why the rings can't be judged
    bool finishedPlan = false;  // a rollout that is over: whoever is still silent is no longer waited for

    static Report read(const Sources& s);
    Summary summary(int ring = -1) const; // all rings, or one

    bool complete() const { return summary().complete(); }

    // 0 all succeeded · 3 some failed · 4 some did not run or never answered · (5 is the caller's: it stopped waiting)
    int exitCode(int ring = -1) const;
    static constexpr int kFailed = 3;
    static constexpr int kNoAnswer = 4;
    static constexpr int kTimedOut = 5;
    static std::string nameOf(const base::Json& machine); // as the console shows it

private:
    class Reader;

    static bool marked(const base::Json& v);
    static bool contains(const std::vector<std::string>& v, const std::string& x);
    static std::vector<std::string> strings(const base::Json& a);
};

} // namespace updraft::results
