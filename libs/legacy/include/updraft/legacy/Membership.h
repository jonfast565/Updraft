// +--------------------------------------------------------------------------------------------------+
// | File:        Membership.h                                                                        |
// | Description: This computer as a member of its fleet: joining with a code, reports, the settings  |
// |              the fleet made for it, and its next key.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/discover/FoundPlace.h"
#include "updraft/legacy/Commands.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/DeskWire.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/KeptLine.h"
#include "updraft/legacy/State.h"
#include "updraft/legacy/Waiting.h"
#include "updraft/model/SealedPost.h"
#include "updraft/model/Trust.h"

#include <functional>
#include <optional>
#include <string>

namespace updraft::legacy
{

// This computer as a member of its fleet: joining with a code, reports, the settings the fleet made for it, and its
// next key. All of it goes through SealedPost to the server's port for old clients. The key is worked out, never made
// from random numbers of this computer: the first one from the code's secret half, the next ones from the one before
// and random bytes of the server.
class UPDRAFT_LEGACY_EXPORT Membership
{
public:
    using Json = base::Json;
    using Save = std::function<bool(std::string* why)>;

    // `machine`: what the fleet calls this computer.
    Membership(Host& host, const Config& config, State& state, Trust& trust, std::string machine, Save save)
        : m_host(host),
          m_config(config),
          m_state(state),
          m_trust(trust),
          m_machine(std::move(machine)),
          m_save(std::move(save))
    {}

    // Says what is new here and takes what the fleet decided. "" or why it did not work; `newSettings`: some came that
    // have to be read.
    // `about`: records about this computer as it is now, sent when they changed and once a day.
    // `commands`: sends what they gave back, and hands over new ones, unless `take` is off or there are new settings to
    // read first.
    std::string talk(const Json& about, Commands& commands, bool take, bool* newSettings);

    // Whether anything waits for this computer. `editions`: of policy and catalogue as it has them, null = the server
    // publishes none for it. Nothing is written for it, and a server that is not where it was is not looked for.
    Waiting hear(const Commands& commands, const Json& editions);

    // One request to the machine's side of a session at the server's relay, whose ticket came with the command
    // (Desk::Relay).
    std::string relay(const std::string& session, const Json& body, int* status, Json* answer);

    // The same as one connection that stays open both ways (Desk::Open); null where that can't be.
    std::unique_ptr<DeskWire> line(const std::string& session, const std::string& link, const std::string& ticket);

    // One about the files of a command (FileOrders::Post).
    std::string files(const std::string& what, const Json& body, int* status, Json* answer);
    void tellNow(const Json& report); // one report, in the middle of long work; when it is lost, the next one tells

    std::string ticket(const std::string& session) const { return m_tickets[session].asString(); }

    std::int64_t signing() const { return m_signing / 1000; } // seconds the last signature took

    static std::string dropCode(Host& host,
                                const std::string& folder); // takes the code out of config.jsn: "" or why not

    void goWhereItWas(); // to where the server was found last, if that is still one of the fleet's

    bool reached() const { return m_reached; } // the server answered the last talk(), so the settings in force work

private:
    static Address place(const Config& c);

    std::string findServer(); // and where it is now
    std::string greet();
    bool isVouched(
        const std::string&
            // by the code this computer is about to join with      // the server at that address: "" or why it is none
            // of the fleet's
            key);
    bool goTo(const discover::FoundPlace& place);
    std::string search(const std::string& why);
    std::string quick(const std::string& path, const Json& body, int* status, Json* answer);
    std::string ask(const std::string& path, const Json& body,
                    SealedPost::Answer* out); // and remembers what the next one needs
    std::string post(const std::string& path, const Json& body, SealedPost::Answer* out);
    const std::string&
    sharedWith(const std::string& mySecret); // Crypto::agree with the server, worked out once for each key
    std::string join();
    std::string beMember();
    Json news(const Json& about, bool tell) const;
    Json request(const Json& reports, const Commands& commands, bool take) const;
    std::string renew(const std::string& random);
    std::string send(std::vector<Json>& records); // in several requests; those that got there are taken out
    std::string say(const Json& body,
                    SealedPost::Answer* out); // a report; once more when this computer's counter was behind
    bool waitsForHelp() const;                // a request that is not closed
    bool settings(const Json& answer);        // true = there are new ones
    void heard(const Json& answer);           // the rules this computer fails, and what became of requests for help
    void noteHelp(const std::string& id, const std::string& state);
    std::string authorization(const std::string& path, const std::string& body);

    std::string save() const
    {
        std::string why;

        m_save(&why);
        return why;
    }

    Host& m_host;
    const Config& m_config;
    State& m_state;
    Trust& m_trust;
    std::string m_machine;
    Save m_save;
    std::string m_server; // its key
    KeptLine m_line{ m_host };

    struct
    {
        std::string mine;
        std::string server;
        std::string key;
    } m_shared;

    std::int64_t m_signing = 0; // milliseconds
    bool m_reached = false;
    Json m_tickets; // of the last answer, by session
};

} // namespace updraft::legacy
