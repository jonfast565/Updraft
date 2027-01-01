// +--------------------------------------------------------------------------------------------------+
// | File:        OwnServer.h                                                                         |
// | Description: The fleet server that was set up in the console: its program is a copy in the       |
// |              server's own folder, one folder for each version, because the console's own files   |
// |              are replaced under it.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_setup/Export.h"
#include "updraft/fleet_setup/ServerService.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string>

namespace updraft::fleet_setup
{

// The fleet server that was set up in the console: its program is a copy in the server's own folder, one folder for
// each version, because the console's own files are replaced under it. A newer console brings a newer server; one that
// doesn't answer gives way to the one before. It belongs to the person who set it up, so the console does this and not
// the agent.
class UPDRAFT_FLEET_SETUP_EXPORT OwnServer
{
public:
    // The server that comes with this console: bin/ (and lib/), and a file `version`.
    struct UPDRAFT_FLEET_SETUP_EXPORT Carried
    {
        std::string dir;
        std::string version;
        static std::optional<Carried> at(const std::string& dir);
        static std::optional<Carried> usual();
    };

    struct Patience
    {
        std::chrono::milliseconds answer{ 180000 };
        std::chrono::milliseconds stays{ 5000 };
    }; // an answer may take a copy of the data

    struct Outcome
    {
        std::string version;
        std::string problem;
    }; // the one that runs now, and why it isn't the newer one

    OwnServer(std::string folder, std::shared_ptr<ServerService> service);

    void setPatience(Patience p) { m_patience = p; }

    static constexpr const char* kReady =
        "ready"; // in the server's folder: "<version> <process>", written once it listens
    static constexpr const char* kCertificate = "tls.pem"; // one made here, which only the fleet vouches for
    static constexpr const char* kCertificateKey = "tls.key";
    static constexpr const char* kAddress = "address"; // where others reach it

    static std::string usualFolder();
    // A server with a certificate that was made here is no stranger to this computer: from now on this program reaches
    // it directly, whatever this computer's address is today. The folder is the person's own. False: there is none.
    static bool goDirect(const std::string& folder);
    static void stopDirect(const std::string& folder);

    std::string bring(const Carried& c, std::string* program) const; // "" or why it could not be copied
    std::string note(const std::string& version) const;              // that this one is used
    std::string used() const;                                        // "" when the program is not a copy of ours
    bool due(const Carried& c) const; // newer than the one that is used, and not one that failed
    Outcome update(const Carried& c, const std::atomic<bool>& stop); // takes seconds; for a worker thread

private:
    static std::string line(const std::string& file);

    std::string at(const std::string& name) const { return m_folder + "/" + name; }

    std::string programOf(const std::string& version) const;
    std::string run(const std::string& version, const std::atomic<bool>& stop); // "" once it answers and stays
    void tidy(const std::string& now, const std::string& before) const;
    std::string m_folder;
    std::shared_ptr<ServerService> m_service;
    Patience m_patience;
};

} // namespace updraft::fleet_setup
