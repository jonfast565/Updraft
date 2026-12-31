#include "FakeLinux.h"

#include "updraft/base/Text.h"
#include "updraft/machine_facts/BlockDevices.h"
#include "updraft/machine_facts/Posture.h"
#include "updraft/machine_facts/PostureCollector.h"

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
