// +--------------------------------------------------------------------------------------------------+
// | File:        RequestDoor.h                                                                       |
// | Description: Where every request comes in: finds out who asks, lets them through, and hands the  |
// |              request to the class of its area.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountsApi.h"
#include "AlertDesk.h"
#include "Caller.h"
#include "CommandsApi.h"
#include "DeskRelay.h"
#include "FilesApi.h"
#include "FleetMetrics.h"
#include "HelpDesk.h"
#include "LiveChannel.h"
#include "MachineDoor.h"
#include "MachinesApi.h"
#include "McpDoor.h"
#include "OAuthDoor.h"
#include "ResultsApi.h"
#include "ServerStores.h"
#include "SigningApi.h"
#include "UpdateFolder.h"
#include "updraft/httpserver/HttpServer.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

// Where every request comes in: finds out who asks, lets them through, and hands the request to the class of its area.
class RequestDoor
{
public:
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    struct Around
    {
        std::mutex& lock;     // one request at a time
        const bool& stopping; // under it: the relay and the accounts are going away
        const ServerStores& stores;
        DeskRelay& desk;
        UpdateFolder& updates;
        const RetentionPolicy& retention;
        std::function<std::uint16_t()> port;
        // some are made later than this, and some never
        const std::unique_ptr<FleetMetrics>& metrics;
        const std::unique_ptr<MachineDoor>& machineDoor;
        const std::unique_ptr<McpDoor>& mcp;
        const std::unique_ptr<OAuthDoor>& oauth;
        const std::unique_ptr<AccountsApi>& accounts;
        const std::unique_ptr<LiveChannel>& live;
        const std::unique_ptr<MachinesApi>& machinesApi;
        const std::unique_ptr<AlertDesk>& alerts;
        const std::unique_ptr<HelpDesk>& help;
        const std::unique_ptr<SigningApi>& signingApi;
        const std::unique_ptr<CommandsApi>& commandsApi;
        const std::unique_ptr<FilesApi>& filesApi;
        const std::unique_ptr<ResultsApi>& resultsApi;
    };

    explicit RequestDoor(const Around& around)
        : m_around(around)
    {}

    void take(const ResponderPtr& s, const Request& r); // takes the lock
    // One request of somebody who said who they are, from the console's door or a program's (McpDoor); with the lock.
    void takeFrom(const ResponderPtr& s, const Request& r, const Caller& caller);
    void recheckDesktops();
    void noteRefused(const Request& request, const std::string& why);

private:
    void handleAdmitted(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool ofOthers(const Request& r, const Caller& caller) const; // a command that this key may not look into
    void handleDesk(const ResponderPtr& s, const Request& r);
    void handleAudit(const ResponderPtr& s, const Request& r);
    void handleDeskTicket(const ResponderPtr& s, const Request& r, const Caller& caller);

    const Around m_around;
};
