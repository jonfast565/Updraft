#include "JobFollower.h"

#include "updraft/base/Json.h"
#include "updraft/base/ProgressText.h"

#include <cstdio>
#include <iostream>

using namespace updraft;

void JobFollower::onEvent(const std::string& name, const base::Json& e)
{
    if (!ours(e))
    {
        return;
    }

    m_job = int(e["job"].asInt());

    if (name == "jobProgress")
    {
        std::string stage = e["detail"].asString();

        if (const std::string& item = e["item"].asString(); !item.empty())
        {
            stage += " · " + item;
        }

        m_bar.update(e["progress"].asNumber(), stage);
    }
    else if (name == "jobFinished")
    {
        m_finished = e;
        m_result = e["ok"].asBool() ? kOk : kFail;

        if (m_result == kOk)
        {
            m_bar.finish();
        }
    }
}

int JobFollower::report() const
{
    const std::string took = base::ProgressText::duration(m_finished["seconds"].asNumber(-1));
    if (m_result == kOk)
    {
        std::cout << m_finished["kind"].asString() << " " << m_finished["product"].asString() << " "
                  << m_finished["version"].asString() << ": done in " << took << "\n";
    }
    else
    {
        std::cerr << "error: " << m_finished["error"].asString() << "\n";
    }

    return m_result;
}

bool JobFollower::ours(const base::Json& e) const
{
    if (m_job >= 0)
    {
        return e["job"].asInt() == m_job;
    }

    const std::string& version = m_params["version"].asString();

    return e["product"].asString() == m_params["product"].asString() &&
           (version.empty() || e["version"].asString() == version);
}
