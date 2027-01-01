// +--------------------------------------------------------------------------------------------------+
// | File:        NewFleet.h                                                                          |
// | Description: Founds a fleet on this computer in one go: the root, the first person's signing     |
// |              key, a fleet server with that person as its admin, and the trust file that says     |
// |              what the two may sign.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/base/PasswordHash.h"
#include "updraft/certs/Certificate.h"
#include "updraft/certs/TrustEditor.h"
#include "updraft/fleet_setup/OwnServer.h"
#include "updraft/fleet_setup/ServerService.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"

#include <memory>
#include <optional>
#include <string>

namespace updraft::fleet_setup
{

// Founds a fleet on this computer in one go: the root, the first person's signing key, a fleet server with that person
// as its admin, and the trust file that says what the two may sign. Nobody compares a fingerprint: the server's request
// comes from the program itself, on this computer, not from the network. The private keys made here never go to the
// server.
//
//   serve()   makes everything in `folder` and starts the server. Until then, and until adopt(), nothing else on this
//   computer has changed. adopt()   once the person could sign in: saves the keys, and this computer works for the new
//   fleet. undo()    before adopt(): the server is stopped, and everything made is gone again.
class UPDRAFT_FLEET_SETUP_EXPORT NewFleet
{
public:
    struct Wanted
    {
        // person: how others see the name; may be ""
        std::string fleet;
        std::string user;
        std::string person;
        std::string password;
        int port = 8444;
        // for other computers, which need https; all "": this computer only. Without the two files the server makes a
        // certificate itself, which the fleet vouches for (docs/finding-servers.md).
        std::string host;
        std::string tlsCert;
        std::string tlsKey;

        bool open() const { return !host.empty() || !tlsCert.empty() || !tlsKey.empty(); }

        bool ownCertificate() const { return open() && tlsCert.empty(); }
    };

    struct UPDRAFT_FLEET_SETUP_EXPORT Place
    {
        std::string program; // updraftfleetd
        std::string folder;  // must not be there yet
        std::shared_ptr<ServerService> service;
        base::PasswordHash::Cost cost = {};
        int port = 8444; // where the console puts it
        std::optional<OwnServer::Carried>
            carried = {}; // then its program is copied into the folder, and `program` is that copy
        static Place usual();
    };

    static constexpr const char* kServer = "fleet-server"; // the server's account in the trust file

    NewFleet(Place place, keys::KeyRing& ring, keys::KnownFleet& known);
    ~NewFleet();
    NewFleet(const NewFleet&) = delete;
    NewFleet& operator=(const NewFleet&) = delete;

    std::string whyNot() const;   // "" or why no fleet can be set up here
    std::string replaces() const; // the fleet this computer works for now, "" = none
    // Each "" or what is wrong with it; an empty one is for the caller to notice.
    static std::string fleetProblem(const std::string& name);
    static std::string userProblem(const std::string& typed);
    static std::string personProblem(const std::string& name);
    static std::string passwordProblem(const std::string& password, const std::string& user);
    static std::string hostProblem(const std::string& host);
    static std::string pemProblem(const std::string& file, bool key);

    std::string serve(const Wanted& w); // takes a few seconds; "" or why not, and then nothing is left

    int port() const { return m_place.port; }

    const std::string& url() const { return m_url; } // of the server, once it was started

    const std::string& user() const { return m_user; }

    std::string adopt(); // "" or why not; undo() then
    void undo();

private:
    static certs::Issuer::Validity from(std::chrono::seconds lasts);

    std::string make(const Wanted& w);
    std::string askServer(const Wanted& w, std::string* request) const;
    std::string writeConfig(const Wanted& w) const;
    std::string trustThem(const Wanted& w, const std::string& request);

    std::string at(const char* name) const { return m_place.folder + "/" + name; }

    Place m_place;
    keys::KeyRing& m_ring;
    keys::KnownFleet& m_known;
    base::Crypto::KeyPair m_root;
    base::Crypto::KeyPair m_person;
    std::optional<certs::Certificate> m_certificate;
    certs::TrustEditor::Signed m_trust;
    std::string m_url;
    std::string m_user;
    bool m_started = false;
    bool m_adopted = false;
};

} // namespace updraft::fleet_setup
