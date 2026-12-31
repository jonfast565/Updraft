// +--------------------------------------------------------------------------------------------------+
// | File:        FleetApi.h                                                                          |
// | Description: The fleet server's admin API, as the commands of updraftctl ask it, and the names   |
// |              people type for machines.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// The fleet server's admin API, as the commands of updraftctl ask it, and the names people type for machines.
class FleetApi
{
public:
    // GET <server>/admin/fleet; nullopt (and *error) when the server cannot be asked.
    static std::optional<updraft::base::Json> summary(const std::string& server, const std::string& token,
                                                      const std::string& product, const std::string& channel,
                                                      int staleDays, std::string* error);
    // One admin API call; nullopt (and *error) when it can't be made or the server says no. *refused: the server
    // answered.
    static std::optional<updraft::base::Json> call(const std::string& server, const std::string& token,
                                                   const std::string& method, const std::string& path,
                                                   const std::string& body, std::string* error,
                                                   bool* refused = nullptr);
    // The same without cleaning the answer for a terminal: never print it.
    static std::optional<updraft::base::Json> callRaw(const std::string& server, const std::string& token,
                                                      const std::string& method, const std::string& path,
                                                      const std::string& body, std::string* error);
    static std::map<std::string, std::string> queryOf(const std::string& path);
    // The machines a condition holds for (GET /admin/machines?where=); refuses the answer of a server too old to judge
    // one.
    static std::optional<updraft::base::Json> find(const std::string& server, const std::string& token,
                                                   const std::string& where, std::string* error);
    // Machine ids as people have them: a whole id, the start of one, or a machine's label, made whole. An unknown or
    // ambiguous one is refused, because a command signed for it would reach nobody.
    static std::optional<std::vector<std::string>> machineIds(const std::string& server, const std::string& token,
                                                              const std::vector<std::string>& given,
                                                              std::string* error);
    static bool completeIds(updraft::base::CommandLine* p, const std::vector<std::string>& options,
                            std::string* error); // the same for these options
    // Whoever is signed in to that server: the session token in $UPDRAFT_FLEET_SESSION, where a computer has no secret
    // store to keep one in, else the saved sign-in.
    static std::string tokenFor(const std::string& server);

private:
    static bool isWholeId(const std::string& id);
    static std::vector<std::string> idsOf(const updraft::base::Json& machines, const std::string& given);
};
