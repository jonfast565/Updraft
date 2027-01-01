// +--------------------------------------------------------------------------------------------------+
// | File:        MachineDoor.h                                                                       |
// | Description: What machines ask under /v1/: joining, the next key, reports with the answers to    |
// |              them, files, and the live channel.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertDesk.h"
#include "CommandQueue.h"
#include "DeskRelay.h"
#include "FilesApi.h"
#include "FleetTrust.h"
#include "LiveChannel.h"
#include "MachineRegister.h"
#include "MachineStore.h"
#include "RemovedData.h"
#include "ReportStore.h"
#include "SettingsDesk.h"
#include "UpdateFolder.h"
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

// What machines ask under /v1/: joining, the next key, reports with the answers to them, files, and the live channel.
// All but joining, and the fleet's papers for who joins, is signed with the machine's key, and who it is comes from
// that alone. The server's lock is held.
class MachineDoor
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    struct Around
    {
        updraft::db::Database& db;
        MachineRegister& enrollments;
        MachineStore& machines;
        ReportStore& reports;
        RemovedData& removed;
        CommandQueue& commands;
        SettingsDesk& settings;
        AlertDesk& alerts;
        DeskRelay& desk;
        UpdateFolder& updates;
        LiveChannel& live;
        FleetTrust& trust;
        FilesApi& files;
        std::function<void(const std::string& body)> took; // tests: every body that was accepted; may be empty
    };

    explicit MachineDoor(Around around)
        : m_around(std::move(around))
    {}

    bool handle(const ResponderPtr& s, const Request& r);           // false for a path it does not own
    OwnKey::Answer answer(const Request& r);                        // joining, renewing and reports, however they came
    Json takeReports(const std::string& machine, const Json& sent); // of a machine that proved who it is; the answer

private:
    OwnKey::Answer takeReport(const Request& r, const std::string& machine);
    OwnKey::Answer papers(const std::string& code, updraft::base::TimePoint now) const; // discover::FleetPapers
    OwnKey::Answer papersFor(const std::string& question) const;
    OwnKey::Answer papersWith(const MachineRegister::Vouched& vouched) const;
    void answerFor(const std::string& machine, const Json& sent, Json* answer);
    Json ticketsFor(const Json& commands); // of the sessions these commands open

    Around m_around;
};
