// +--------------------------------------------------------------------------------------------------+
// | File:        JobFollower.h                                                                       |
// | Description: --wait: the job's progress events drawn as a bar until its jobFinished arrives.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ConsoleProgress.h"
#include "updraft/base/Json.h"

#include <cstdio>

using namespace updraft;

// --wait: the job's progress events drawn as a bar until its jobFinished arrives.
class JobFollower
{
public:
    static constexpr int kOk = 0;
    static constexpr int kFail = 1;

public:
    JobFollower(const base::Json& params, base::ConsoleProgress& bar)
        : m_params(params),
          m_bar(bar)
    {}

    void onEvent(const std::string& name, const base::Json& e);

    bool done() const { return m_result >= 0; }

    void lost()
    {
        m_result = kFail;
        m_finished = base::Json().set("error", "the agent went away");
    }

    int report() const;

private:
    // Until the job number is known, a job is ours when it is for the product (and version) asked for.
    bool ours(const base::Json& e) const;

    const base::Json& m_params;
    base::ConsoleProgress& m_bar;
    int m_result = -1;
    int m_job = -1;
    base::Json m_finished = base::Json::Object();
};
