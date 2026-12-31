// +--------------------------------------------------------------------------------------------------+
// | File:        OwnSetup.h                                                                          |
// | Description: Turns Updraft's own updates on for a computer that belongs to no fleet: the first   |
// |              agent.json, which goes by HomeFleet.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/HttpClient.h"
#include "updraft/model/HomeFleet.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace updraft::agent
{

// Turns Updraft's own updates on for a computer that belongs to no fleet: the first agent.json, which goes by
// HomeFleet. All or nothing: the trust file, the policy and the catalogue are fetched and checked before anything is
// written, and an agent.json that works is never touched, but for a new token where it goes by HomeFleet already.
class UPDRAFT_AGENT_EXPORT OwnSetup
{
public:
    struct Place
    {
        HomeFleet home;
        std::string config; // agent.json
        std::string stateDir;
        Scope scope = Scope::System;
        GitHubConfig github; // where GitHub is; the token is the person's
    };

    // Why a computer can't have them, or needs none; the window has the words.
    static constexpr const char* kNoSource = "no-source";    // built without a root certificate
    static constexpr const char* kSetUp = "set-up";          // agent.json is there and works
    static constexpr const char* kBroken = "broken";         // it is there and doesn't
    static constexpr const char* kUnreadable = "unreadable"; // it is there, and only an administrator may read it
    static constexpr const char* kFolder = "folder";         // its folder belongs to somebody else

    static Place usual(Scope scope);

    OwnSetup(Place place, io::HttpClient& http);

    std::string whyNot() const;
    void look(std::function<void(bool open)> then);
    // Fetches and checks everything with this token ("" = without): "" or why not. Writes nothing.
    void check(const std::string& token, base::TimePoint now, std::function<void(const std::string& why)> then);
    std::string begin(); // after check(): writes agent.json; "" or why not, and then nothing is left
    void undo();         // when the agent didn't start with it

private:
    static bool isSample(const std::string& text);
    void fetch(std::size_t index, base::TimePoint now, std::function<void(const std::string&)> then);
    std::string problem(base::TimePoint now) const;
    std::string said(const base::Error& e) const;

    Place m_place;
    io::HttpClient& m_http;
    std::unique_ptr<GitHubClient> m_github;
    std::string m_token;
    std::string m_config; // checked: what will be written
    std::map<std::string, std::string> m_files;
    std::optional<std::string> m_before;
    bool m_begun = false;
};

} // namespace updraft::agent
