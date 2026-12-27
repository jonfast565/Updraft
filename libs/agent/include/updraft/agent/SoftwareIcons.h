// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareIcons.h                                                                     |
// | Description: The pictures of the catalogue's packages, each fetched from the update source when  |
// |              somebody first looks at it, and kept in a folder.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Time.h"
#include "updraft/github/ReleaseSource.h"

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

namespace updraft::agent
{

// The pictures of the catalogue's packages, each fetched from the update source when somebody first looks at it, and
// kept in a folder. The catalogue names them by SHA-256, so what is kept needs no signature of its own. Nothing here
// decodes one.
class UPDRAFT_AGENT_EXPORT SoftwareIcons
{
public:
    using Fetch = std::function<void(const std::string& path, ReleaseSource::Done<FetchedFile> done)>;
    using Came = std::function<void(const std::string& hash, bool ok)>;
    // `beside`: the path of the catalogue at the update source; the pictures lie in a folder next to it.
    SoftwareIcons(std::string folder, const std::string& beside, Fetch fetch, Came came);

    struct Answer
    {
        std::string png;     // "" when it is not here
        bool coming = false; // `came` tells when it is, or that it can't be had
    };

    Answer get(const std::string& hash, base::TimePoint now); // the caller has checked that the catalogue names it
    void keepOnly(const std::set<std::string>& named);        // what a new catalogue still names

    static constexpr std::size_t kMost = 64 * 1024 * 1024; // the folder; the oldest go first
    static constexpr int kAtOnce = 4;
    static constexpr std::chrono::minutes kAgain{ 10 }; // after one that could not be had

private:
    std::string file(const std::string& hash) const;
    void pump();
    void fetched(const std::string& hash, const base::Result<FetchedFile>& f);
    void makeRoom() const;

    std::string m_folder;
    std::string m_beside;
    Fetch m_fetch;
    Came m_came;
    std::set<std::string> m_running;
    std::deque<std::string> m_waiting;
    std::map<std::string, base::TimePoint> m_failed;
    base::TimePoint m_now{};
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::agent
