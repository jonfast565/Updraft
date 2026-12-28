#include "support/File.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"

#include <string>

namespace reference
{

// The Qt file registry the std one replaced, kept to compare against on random operation sequences.

} // namespace reference

using updraft::uds::RegTree;
using updraft::uds::Registry;

class TstUdsRegistry
{
public:
    void refusesADamagedFile()
    {
        ::updraft::test::TempDir dir;
        for (const std::string& bad :
        {
            std::string("{not json"), std::string("[1,2]"), std::string(R"({"hkcu\\x": {"n": {"t": 1, "v": "a"}}})")
        })
        {
            ::updraft::test::File f(dir.filePath("registry.json"));

            REQUIRE(f.open(::updraft::test::File::WriteOnly | ::updraft::test::File::Truncate));
            f.write(bad);
            f.close();

            std::string err;

            REQUIRE(!Registry::open(dir.path(), &err));
            REQUIRE(!err.empty());

            ::updraft::test::File check(dir.filePath("registry.json"));

            REQUIRE(check.open(::updraft::test::File::ReadOnly));
            UPDRAFT_COMPARE(check.readAll(), bad); // left as it was
        }
    }

    void undoRecordsRoundTrip()
    {
        RegTree tree
        {
            {
                "hkcu\\software\\a",
                { { "n", { "sz", "1" } }, { "", { "multi", "a\nb" } } }
            },
            {
                "hkcu\\software\\a\\b",
                {}
            }
        };

        RegTree back;

        REQUIRE(Registry::treeFromJson(Registry::treeUndo("/r", tree)["tree"], &back));
        REQUIRE(back == tree);
        REQUIRE(!Registry::treeFromJson(updraft::base::Json("x"), &back));
    }
};

UPDRAFT_CASE(TstUdsRegistry, refusesADamagedFile)
UPDRAFT_CASE(TstUdsRegistry, undoRecordsRoundTrip)
