#include "FakeLinux.h"

#include "updraft/agent/BlockDevices.h"
#include "updraft/agent/Posture.h"
#include "updraft/agent/PostureCollector.h"
#include "updraft/base/Text.h"

#include <map>

using namespace updraft;
using namespace updraft::agent;

std::map<std::string, std::string> FakeLinux::collect()
{
    const auto exec = [this](const std::string& program, const std::vector<std::string>& args)
    {
        const std::string line = program + " " + base::Text::join(args, " ");

        m_ran.insert(line);

        const auto it = m_answers.find(line);

        return it == m_answers.end() ? Outcome{} : it->second;
    };

    std::map<std::string, std::string> out;

    const Posture posture = PostureCollector::fromRoot(m_dir.path(), exec);
    for (const auto& [key, fact] : posture.facts)
    {
        out[key] = said(fact);
    }

    return out;
}
