// +--------------------------------------------------------------------------------------------------+
// | File:        TrustOption.h                                                                       |
// | Description: Whose signatures count, for a command that signs or checks something.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/Trust.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

// Whose signatures count, for a command that signs or checks something. The root is the one a person chose for this
// computer (`updraftctl fleet trust ROOT.pem`) or --root FILE; it never comes from a server. The trust file is found
// where the machines find theirs.
class TrustOption
{
public:
    struct Files
    {
        std::string json;
        std::string signature;
        std::string roots;
    }; // roots: roots.json, "" when there is none

    using Fetch = std::function<std::optional<Files>(std::string* why)>; // nullopt: there is none to be had

    static void add(updraft::base::CommandLine* p); // --root and --trust
    static std::optional<updraft::Trust> find(const updraft::base::CommandLine& p, const Fetch& fetch,
                                              std::string* why);
    // The same with the roots and accounts behind it: what this computer knows, or for --root a fleet that is forgotten
    // afterwards.
    // `files`: the trust file it goes by, as it is published.
    static std::shared_ptr<updraft::keys::KnownFleet> fleet(const updraft::base::CommandLine& line, const Fetch& fetch,
                                                            std::string* why, Files* files = nullptr);
    static bool given(const updraft::base::CommandLine& p); // whether find() has a root to start from
    static Fetch fromServer(const std::string& server);     // its update folder, which anybody may read
    static Fetch beside(const std::string& policyFile);     // trust.json next to a policy on this computer

    // The account a key belongs to, "" when the trust file knows no such key.
    static std::string accountOf(const updraft::Trust& trust, const std::string& secretKey);

private:
    static std::string env(const char* name);

    static std::string rootFile(const updraft::base::CommandLine& p);
    static std::optional<Files> read(const std::string& file, std::string* why);

    // What this computer knows, or for a root in a file a fleet that is forgotten afterwards; nullptr when that file
    // is no good.
    static std::shared_ptr<updraft::keys::KnownFleet> fleetOf(const std::string& rootAt, std::string* why);
    // Takes the trust file that was found; false when it is refused and nothing else counts. `chosen`: a person named
    // that file.
    static bool take(updraft::keys::KnownFleet* fleet, const std::optional<Files>& found, bool chosen,
                     std::string* why);
    static void switchToNewKey(updraft::keys::KnownFleet* fleet);
};
