#include "support/File.h"
#include "support/FileInfo.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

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

    void keysHaveOneForm()
    {
        UPDRAFT_COMPARE(Registry::key("hkcu", "/Software/Acme/"), std::string("HKCU\\Software\\Acme"));
        UPDRAFT_COMPARE(Registry::key("HkCr", "a/b\\c"), std::string("HKCR\\a\\b\\c"));
        UPDRAFT_COMPARE(Registry::key("HKLM", "\\\\Software"), std::string("HKLM\\Software"));
        UPDRAFT_COMPARE(Registry::key("HKLM", "\u00dcn\u00ef"), std::string("HKLM\\\u00dcn\u00ef"));
        UPDRAFT_COMPARE(Registry::key("hklm", ""), std::string("HKLM"));

        for (const auto& [hive, key] :
             std::vector<std::pair<std::string, std::string>>
             {
                 { "", "a" },
                 { "HKLM2", "a" },
                 { "HKU", "a" },
                 { "HKLM", "a\\\\b" },
                 { "HKLM", "x\ny" },
                 { "HKLM", std::string("a\0b", 3) }
             })
        {
            UPDRAFT_COMPARE(Registry::key(hive, key), std::string());
        }
    }

    // The registry of a sandbox: names in any case are the same, and what is saved reads back.
    void aSandboxKeepsAndForgets()
    {
        ::updraft::test::TempDir dir;
        std::string err;
        auto registry = Registry::open(dir.path(), &err);
        updraft::uds::RegValue value;

        REQUIRE_MESSAGE(registry, err);
        REQUIRE(registry->set("HKCU\\Software\\\u00dcn\u00ef", "N\u00e4me", { "expand", "%HOME%\\x" }, &err));
        REQUIRE(registry->set("HKCU\\Software\\\u00dcn\u00ef\\Deep", "", { "sz", "1" }, &err));
        REQUIRE(registry->set("HKCU\\Software\\Other", "a", { "dword", "7" }, &err));
        registry = Registry::open(dir.path(), &err);
        REQUIRE_MESSAGE(registry, err);
        REQUIRE(registry->get("HKCU\\SOFTWARE\\\u00dcN\u00cf", "N\u00c4ME", &value));
        REQUIRE((value.type == "expand" && value.data == "%HOME%\\x"));
        REQUIRE((!registry->get("HKCU\\Software\\\u00dcn\u00ef", "none", &value) &&
                 !registry->get("HKCU\\None", "a", &value)));

        const RegTree tree = registry->snapshot("HKCU\\Software\\\u00fcn\u00ef");

        UPDRAFT_COMPARE(tree.size(), std::size_t(2)); // with the key below it, without its neighbour
        REQUIRE(registry->removeTree("HKCU\\Software\\\u00dcn\u00ef", &err));
        REQUIRE((!registry->keyExists("HKCU\\Software\\\u00dcn\u00ef\\Deep") &&
                 registry->keyExists("HKCU\\Software\\Other")));
        REQUIRE(registry->restoreTree(tree, &err));
        REQUIRE(registry->snapshot("HKCU\\Software\\\u00dcn\u00ef") == tree);

        // a key goes only once nothing is in it, and with the last one the file
        REQUIRE(!registry->removeKeyIfEmpty("HKCU\\Software\\Other"));
        REQUIRE(registry->removeValue("HKCU\\Software\\Other", "A", &err));
        REQUIRE(registry->keyExists("HKCU\\Software\\Other"));
        REQUIRE(registry->removeKeyIfEmpty("HKCU\\Software\\Other"));
        REQUIRE(!registry->keyExists("HKCU\\Software\\Other"));
        REQUIRE(registry->removeTree("HKCU\\Software", &err));
        REQUIRE(!::updraft::test::FileInfo::exists(dir.filePath("registry.json")));
    }
};

UPDRAFT_CASE(TstUdsRegistry, refusesADamagedFile)
UPDRAFT_CASE(TstUdsRegistry, undoRecordsRoundTrip)
UPDRAFT_CASE(TstUdsRegistry, keysHaveOneForm)
UPDRAFT_CASE(TstUdsRegistry, aSandboxKeepsAndForgets)
