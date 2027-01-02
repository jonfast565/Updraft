// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubOrg.h                                                                         |
// | Description: GitHub, as its guide describes it, with one organization and one App.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/build_pool/GitHubRunners.h"

#include <map>
#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::build_pool;

// GitHub, as its guide describes it, with one organization and one App. It checks the App's signature itself.
struct GitHubOrg
{
    struct Runner
    {
        std::string name;
        bool busy = false;
        std::string version = "2.330.0";
    };

    base::TimePoint clock = base::Time::parseIso("2027-01-02T08:00:00Z").value();
    std::string key = newKey(2048); // made here for this run, kept nowhere
    std::map<std::int64_t, Runner> runners;
    std::vector<std::string> calls;
    std::set<std::string> tokens; // those that still count
    std::string lastBody;
    std::string lastBearer;
    int away = 0; // answers with this status; 0 = is there
    bool noAnswer = false;
    bool noRight = false; // the App lost it
    bool isPublic = false;
    bool loses = false; // the registration is made, its answer lost
    int others = 0;     // groups and runners of other people

    static std::string newKey(int bits);

    GitHubRunners client();
    GitHubRunners::Answer run(const std::string& method, const std::string& path, const std::string& bearer,
                              const std::string& body);
    int asked(const std::string& start) const;

private:
    bool isApp(const std::string& bearer) const;
    GitHubRunners::Answer list(const std::string& path) const;
    GitHubRunners::Answer add(const std::string& body);
    GitHubRunners::Answer groups(const std::string& path) const;
    static base::Json told(std::int64_t id, const Runner& r);

    static int pageOf(const std::string& path);
};
