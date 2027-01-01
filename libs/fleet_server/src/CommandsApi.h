// +--------------------------------------------------------------------------------------------------+
// | File:        CommandsApi.h                                                                       |
// | Description: Commands on their way to machines: the queue, those that wait for a second person,  |
// |              drafts of programs and what automation may do.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "AutomationApprover.h"
#include "Caller.h"
#include "CommandDrafts.h"
#include "CommandQueue.h"
#include "DeskRelay.h"
#include "FilesApi.h"
#include "FleetTrust.h"
#include "LiveChannel.h"
#include "PendingCommands.h"
#include "RemovedData.h"
#include "RetentionPolicy.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Commands on their way to machines: the queue, those that wait for a second person, drafts of programs and what
// automation may do. The server only passes on what a person approved; push() is the one way into the queue.
class CommandsApi
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    struct Around
    {
        CommandQueue& commands;
        PendingCommands& pending;
        CommandDrafts& drafts;
        AutomationApprover& automation;
        RemovedData& removed;
        FleetTrust& trust;
        AuditLog& audit;
        DeskRelay& desk;
        LiveChannel& live;
        FilesApi& files;
        const RetentionPolicy& retention;
    };

    explicit CommandsApi(Around around)
        : m_around(std::move(around))
    {}

    bool handle(const ResponderPtr& s, const Request& r, const Caller& by); // false for a path it does not own
    std::string push(const std::string& envelope, const DeskRelay::Holder& holder, updraft::base::TimePoint now,
                     std::string* id); // "" or why not

private:
    bool commands(const ResponderPtr& s, const Request& r, const Caller& by);
    bool pending(const ResponderPtr& s, const Request& r);
    bool drafts(const ResponderPtr& s, const Request& r, const Caller& by);
    bool automation(const ResponderPtr& s, const Request& r, const Caller& by);
    std::string wait(const Json& body, updraft::base::TimePoint now, std::string* id); // for a second person
    void wake(std::string_view envelope); // tells the agents a command was queued

    Around m_around;
};
