// The copy of the server's database from before a newer version opens it, and the way back to the version before.
#include "../../apps/updraft-fleet-server/DataCopies.h"
#include "../../apps/updraft-fleet-server/ReportStore.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/db/Database.h"

#include <thread>

using namespace updraft;
using base::Fs;

namespace
{

struct TstDataCopies
{
    test::TempDir dir;
    std::string file;

    void fresh(const char* name)
    {
        REQUIRE(Fs::makeDirs(dir.path() + "/" + name));
        file = dir.path() + "/" + name + "/fleet.sqlite";
    }

    void write(int n)
    {
        const auto db = db::Database::open("sqlite:" + file, nullptr);

        REQUIRE((db && db->execute("CREATE TABLE IF NOT EXISTS t (n INTEGER)") &&
                 db->execute("INSERT INTO t VALUES (?)", { n })));
    }

    static std::int64_t rows(const std::string& of)
    {
        const auto db = db::Database::open("sqlite:" + of, nullptr);

        return db ? std::get<std::int64_t>(db->scalar("SELECT count(*) FROM t").value()) : -1;
    }

    void oneForEachNewVersion()
    {
        fresh("oneForEachNewVersion");
        UPDRAFT_COMPARE(DataCopies::before(file, "1.0.0"), std::string()); // a new server has nothing to copy
        REQUIRE(DataCopies::all(file).empty());
        write(1);
        UPDRAFT_COMPARE(DataCopies::before(file, "1.0.0"), std::string()); // the same version again
        REQUIRE(DataCopies::all(file).empty());
        UPDRAFT_COMPARE(DataCopies::before(file, "1.1.0"), std::string());
        write(2);

        const std::string first = file + ".before-1.1.0";

        UPDRAFT_COMPARE(DataCopies::all(file), std::vector<std::string>{ first });
        UPDRAFT_COMPARE(rows(first), 1);
        UPDRAFT_COMPARE(rows(file), 2);
        REQUIRE(base::TrustedPath::isPrivate(first)); // it holds password hashes
    }

    void theLastTwoStay()
    {
        fresh("theLastTwoStay");
        write(1);

        for (const char* version : { "1.0.0", "1.1.0", "1.2.0" })
        {
            UPDRAFT_COMPARE(DataCopies::before(file, version), std::string());
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        UPDRAFT_COMPARE(DataCopies::all(file),
                        (std::vector<std::string>{ file + ".before-1.2.0", file + ".before-1.1.0" }));
    }

    void onlyFilesHaveCopies()
    {
        fresh("onlyFilesHaveCopies");
        UPDRAFT_COMPARE(DataCopies::before({}, "1.0.0"), std::string());
        REQUIRE(Fs::writeFileAtomic(file, "not a database, but long enough to be taken for one by its size"));
        REQUIRE(!DataCopies::before(file, "1.0.0").empty());
        REQUIRE((DataCopies::all(file).empty() &&
                 !Fs::existsAny(DataCopies::noteFile(file)))); // so the next start tries again
    }
};

}
UPDRAFT_CASE(TstDataCopies, oneForEachNewVersion)
UPDRAFT_CASE(TstDataCopies, theLastTwoStay)
UPDRAFT_CASE(TstDataCopies, onlyFilesHaveCopies)
