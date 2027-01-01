// +--------------------------------------------------------------------------------------------------+
// | File:        ServerSearch.h                                                                      |
// | Description: Finds the fleet server on this network, as the agent does                           |
// |              (docs/finding-servers.md): everybody is asked, and only the signature of one of the |
// |              fleet's servers counts.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/discover/Answer.h"
#include "updraft/discover/Question.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/model/Trust.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::legacy
{

// Finds the fleet server on this network, as the agent does (docs/finding-servers.md): everybody is asked, and only the
// signature of one of the fleet's servers counts.
class UPDRAFT_LEGACY_EXPORT ServerSearch
{
public:
    explicit ServerSearch(Host& host)
        : m_host(host)
    {}

    // `secret`: something that only this computer knows. The question's random bytes come from it and from the time,
    // since these systems have no random numbers.
    std::optional<discover::Answer> server(const Trust& trust, const std::string& machine, const std::string& secret);
    std::vector<discover::Answer> whoMade(const std::string& codeHash, const std::string& secret); // that code

private:
    static constexpr int kPatience = 3000; // milliseconds
    static constexpr std::size_t kMost = 8;
    using Fits = std::function<bool(const discover::Answer&)>;

    std::string fresh(const std::string& secret) const;
    std::vector<discover::Answer> ask(const discover::Question& question, const Fits& fits); // until the first

    Host& m_host;
};

} // namespace updraft::legacy
