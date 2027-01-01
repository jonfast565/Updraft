#include "ServerStores.h"

#include "DataCopies.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/TrustedPath.h"

#include <iostream>

bool ServerStores::open(const std::string& url, const RetentionPolicy& policy, FleetTrust& trust, std::string* err)
{
    if (!openDatabase(url, err))
    {
        return false;
    }

    machines = std::make_unique<MachineStore>(*db);
    commands = std::make_unique<CommandQueue>(*db);
    pending = std::make_unique<PendingCommands>(*db, *commands, trust);
    drafts = std::make_unique<CommandDrafts>(*db);
    shelf = std::make_unique<FileShelf>(*db);
    reports = std::make_unique<ReportStore>(*db, *machines, *commands);
    removed = std::make_unique<RemovedData>(*db, policy);
    retention = std::make_unique<Retention>(*db, policy);
    audit = std::make_unique<AuditLog>(*db, trust);
    return true;
}

bool ServerStores::createTables(std::string* err) const
{
    return reports->createTables(err) && machines->createTables(err) && commands->createTables(err) &&
           pending->createTables(err) && drafts->createTables(err) && shelf->createTable(err) &&
           audit->createTables(err) && retention->createTables(err);
}

void ServerStores::close()
{
    audit.reset();
    retention.reset();
    removed.reset();
    reports.reset();
    machines.reset();
    pending.reset();
    drafts.reset();
    shelf.reset();
    commands.reset(); // the stores hold a reference to the database: they go first
    db.reset();
}

bool ServerStores::noTable(std::string* err) const
{
    if (err)
    {
        *err = "the database refused a table: " + db->lastError();
    }

    return false;
}

std::string ServerStores::sqliteFile(const std::string& url)
{
    if (url.rfind("sqlite:", 0) != 0 || url == "sqlite::memory:")
    {
        return {};
    }

    const std::string path = url.substr(7);

    return path.rfind("//", 0) == 0 ? path.substr(2) : path;
}

bool ServerStores::openDatabase(const std::string& url, std::string* err)
{
    if (const std::string why = DataCopies::before(sqliteFile(url), updraft::base::BuildVersion::text()); !why.empty())
    {
        std::cerr << "note: no copy of the data from before this version: " << why << "\n";
    }

    db = updraft::db::Database::open(url, err);

    if (!db)
    {
        return false;
    }

    Retention::prepareStorage(*db);

    const std::string file = sqliteFile(url);

    if (file.empty())
    {
        return true;
    }

    // It holds password hashes and authenticator secrets now: only this account reads it (main() says so when it can't
    // be).
    for (const char* part : { "", "-wal", "-shm" })
    {
        updraft::base::TrustedPath::restrictToOwner(file + part, nullptr);
    }

    return true;
}
