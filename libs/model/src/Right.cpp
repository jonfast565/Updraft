#include "updraft/model/Right.h"

#include "TrustFileReader.h"

#include <algorithm>

namespace updraft
{

namespace
{

// The rights one kind of service holds; nothing else goes together with them.
const std::vector<std::vector<std::string_view>> kServices
{
    { Right::kPolicy, Right::kSoftware, Right::kSettings },
    { Right::kRelease },
    { Right::kActivation }
};

// The commands automation may sign. fleet::Rights has the same list, and a test compares them: nothing here that shows
// or steers a screen, changes accounts, or makes and boots computers.
constexpr std::string_view kAutomatic[] =
{
    "command:check-now", "command:install", "command:rollback", "command:restart", "command:run-script",
    "command:packages", "command:job", "command:file-job"
};

constexpr std::string_view kPeopleOnly[] =
{
    Right::kGrant, Right::kEnroll, Right::kProtectedSettings, Right::kUnlimitedTime
};

}

bool Right::wellFormed(std::string_view r)
{
    const std::size_t colon = r.find(':');

    if (r.size() > 64)
    {
        return false;
    }

    return colon == std::string_view::npos
               ? TrustFileReader::isWord(r)
               : TrustFileReader::isWord(r.substr(0, colon)) && TrustFileReader::isWord(r.substr(colon + 1));
}

bool Right::known(std::string_view r)
{
    const auto matches = [&](const auto& g)
    {
        return TrustFileReader::has(g, r);
    };

    return TrustFileReader::has(kPeopleOnly, r) || std::any_of(kServices.begin(), kServices.end(), matches);
}

std::string Right::serviceProblem(const std::vector<std::string>& rights)
{
    const std::vector<std::string_view>* mine = nullptr;
    for (const std::string& r : rights)
    {
        if (r.rfind("command:", 0) == 0 || TrustFileReader::has(kPeopleOnly, r))
        {
            return "a service can't hold " + r;
        }

        const auto matches = [&](const auto& g)
        {
            return TrustFileReader::has(g, r);
        };

        const auto group = std::find_if(kServices.begin(), kServices.end(), matches);

        if (group == kServices.end())
        {
            continue;
        }

        if (mine && mine != &*group)
        {
            return "one service can't hold " + r + " and " + rights.front();
        }

        mine = &*group;
    }

    return {};
}

std::string Right::personProblem(const std::vector<std::string>& rights)
{
    return TrustFileReader::has(rights, kActivation) ? std::string("a person can't hold ") + kActivation
                                                     : std::string();
}

bool Right::automatic(std::string_view right)
{
    return TrustFileReader::has(kAutomatic, right);
}

std::string Right::automationProblem(const std::vector<std::string>& rights)
{
    const auto matches = [](const std::string& r)
    {
        return automatic(r);
    };

    const auto it = std::find_if_not(rights.begin(), rights.end(), matches);

    return it == rights.end() ? std::string() : "automation can't hold " + *it;
}

} // namespace updraft
