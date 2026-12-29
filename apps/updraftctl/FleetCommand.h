// +--------------------------------------------------------------------------------------------------+
// | File:        FleetCommand.h                                                                      |
// | Description: updraftctl fleet status|machines|compliance|push|rules|login: the fleet server's    |
// |              admin API from the command line.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet status|machines|compliance|push|rules|login: the fleet server's admin API from the command line.
class FleetCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "fleet"

    // GET <server>/admin/fleet; nullopt (and *error) when the server cannot be asked.
    static std::optional<updraft::base::Json> summary(const std::string& server, const std::string& token,
                                                      const std::string& product, const std::string& channel,
                                                      int staleDays, std::string* error);
    // "newest 2.1.0: 40 attempts, 3 failed (7.5%)"; *above is set when the failure rate passes maxRate.
    static std::string newestVersionLine(const updraft::base::Json& product, double maxRate, bool* above);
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
    using Command = int (*)(const std::vector<std::string>&);

    static const std::map<std::string, Command>& commands(); // the verbs with a class of their own
    static int tartExample(updraft::base::Json vm, const std::string& dir);
    static std::string profilesFor(const std::string& profiles, const std::string& mac);
    static int vm(const std::vector<std::string>& args);
    static updraft::base::CommandLine vmOptions();
    // The VM of the example, without its spec.
    static updraft::base::Json labVm(const std::string& hypervisor, const std::string& mac, const std::string& boot);
    static updraft::base::Json vmSpec(const std::string& guest, const std::string& arch);
    static void sayNext(const std::string& dir, const std::string& guest, const std::string& arch);
    static bool isWholeId(const std::string& id);
    static std::vector<std::string> idsOf(const updraft::base::Json& machines, const std::string& given);
    // The exit code of a verb that has a class of its own; none when it is one of this server's plain ones.
    static std::optional<int> runOther(const std::vector<std::string>& args);
    static int runVerb(updraft::base::CommandLine& line);
    static std::string completeMachines(updraft::base::CommandLine* line); // "", or why it stops here
};
