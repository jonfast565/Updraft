// +--------------------------------------------------------------------------------------------------+
// | File:        ServerStores.h                                                                      |
// | Description: The server's database and the stores on it: opened together, and closed in the      |
// |              order they need.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "CommandDrafts.h"
#include "CommandQueue.h"
#include "FileShelf.h"
#include "FleetTrust.h"
#include "MachineStore.h"
#include "PendingCommands.h"
#include "RemovedData.h"
#include "ReportStore.h"
#include "Retention.h"
#include "RetentionPolicy.h"
#include "updraft/db/Database.h"

#include <memory>
#include <string>

// The server's database and the stores on it: opened together, and closed in the order they need.
class ServerStores
{
public:
    ServerStores() = default;

    ~ServerStores() { close(); }

    ServerStores(const ServerStores&) = delete;
    ServerStores& operator=(const ServerStores&) = delete;

    // `url`: "sqlite:///path", "sqlite::memory:" or "postgres://...".
    bool open(const std::string& url, const RetentionPolicy& policy, FleetTrust& trust, std::string* err);
    bool createTables(std::string* err) const;
    bool noTable(std::string* err) const; // says why; always false
    void close();

    static std::string sqliteFile(const std::string& url); // "" for another engine or in memory

    std::unique_ptr<updraft::db::Database> db;
    std::unique_ptr<MachineStore> machines;
    std::unique_ptr<CommandQueue> commands;
    std::unique_ptr<PendingCommands> pending;
    std::unique_ptr<CommandDrafts> drafts;
    std::unique_ptr<FileShelf> shelf;
    std::unique_ptr<ReportStore> reports;
    std::unique_ptr<RemovedData> removed;
    std::unique_ptr<Retention> retention;
    std::unique_ptr<AuditLog> audit;

private:
    bool openDatabase(const std::string& url, std::string* err);
};
