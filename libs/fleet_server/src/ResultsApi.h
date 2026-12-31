// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsApi.h                                                                        |
// | Description: What became of commands: machines, output, runs and logs of installs, jobs,         |
// |              schedules and rollouts.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "CommandQueue.h"
#include "RemovedData.h"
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

// What became of commands: machines, output, runs and logs of installs, jobs, schedules and rollouts. It changes
// nothing; who read a script or an output goes into the record.
class ResultsApi
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    struct Around
    {
        updraft::db::Database& db;
        CommandQueue& commands;
        RemovedData& removed;
        AuditLog& audit;
    };

    explicit ResultsApi(Around around)
        : m_around(std::move(around))
    {}

    bool handle(const ResponderPtr& s, const Request& r); // false for a path it does not own

private:
    bool command(const ResponderPtr& s, const Request& r);
    bool installs(const ResponderPtr& s, const Request& r);
    bool jobs(const ResponderPtr& s, const Request& r);
    bool schedules(const ResponderPtr& s, const Request& r);
    bool rollout(const ResponderPtr& s, const Request& r);

    Around m_around;
};
