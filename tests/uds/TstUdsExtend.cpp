#include "support/File.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/uds/EnvBackend.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/OpArgs.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/OpOutcome.h"
#include "updraft/uds/OpRegistry.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/Undo.h"

#include <string>

using namespace updraft;
using namespace updraft::uds;

// The runtime is open for extension: new ops, undo kinds, env backends and uninstall replayers register
// themselves; none of these tests touch engine code.
class TstUdsExtend
{
public:
    void platformUndoKinds()
    {
        using updraft::base::Json;
        ::updraft::test::TempDir dir;
        const std::string root = dir.path();

#ifndef _WIN32
        // os_cmd: every command runs; the failures are reported together
        Json cmds = Json::Array{};

        cmds.push(Json(Json::Array{ "/usr/bin/true" }));
        cmds.push(Json(Json::Array{ "/usr/bin/false" }));
        cmds.push(Json(Json::Array{ "/bin/sh", "-c", "touch '" + root + "/ran'" }));

        const std::string why = Undo::apply(Json().set("k", "os_cmd").set("cmds", cmds));

        REQUIRE_MESSAGE(why.find("/usr/bin/false") != std::string::npos, why.c_str());
        REQUIRE(::updraft::test::File::exists(dir.filePath("ran")));
#endif

        // ls_default in a sandbox: the stand-in gets the previous app back, keyed by the lower-cased extension
        UPDRAFT_COMPARE(Undo::apply(Json()
                                        .set("k", "ls_default")
                                        .set("root", root)
                                        .set("ext", ".ÄCME")
                                        .set("bundle", "com.example.viewer")),
                        std::string());

        const auto ls = Json::parse(updraft::test::readAll(dir.filePath("launchservices.json")));

        REQUIRE(ls);
        UPDRAFT_COMPARE((*ls)["defaults"][".äcme"].asString(), std::string("com.example.viewer"));

        // a damaged stand-in is refused and left as it is
        REQUIRE(updraft::test::writeFile(dir.filePath("launchservices.json"), "{oops"));
        REQUIRE(
            !Undo::apply(Json().set("k", "ls_default").set("root", root).set("ext", ".x").set("bundle", "b")).empty());
        UPDRAFT_COMPARE(updraft::test::readAll(dir.filePath("launchservices.json")), std::string("{oops"));

        // service_remove in a sandbox deletes the service's registry tree
        std::string err;

        REQUIRE(Registry::open(root, &err)
                    ->set("HKLM\\SYSTEM\\CurrentControlSet\\Services\\Acme", "Start", { "dword", "2" }, &err));
        UPDRAFT_COMPARE(Undo::apply(Json().set("k", "service_remove").set("root", root).set("name", "Acme")),
                        std::string());
        REQUIRE(!Registry::open(root, &err)->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\Acme"));
    }

    void durableCopyWritesTheBytesAndReportsMissingFiles()
    {
        ::updraft::test::TempDir d;

        REQUIRE(d.isValid());

        ::updraft::test::File src(d.path() + "/src.bin");

        REQUIRE(src.open(::updraft::test::File::WriteOnly));
        src.write("payload");
        src.close();

        const std::string dir = d.path();
        std::string err;

        REQUIRE_MESSAGE(uds::Files::copyFileDurable(dir + "/src.bin", dir + "/sub/dst.bin", &err), err.c_str());

        ::updraft::test::File dst(d.path() + "/sub/dst.bin");

        REQUIRE(dst.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(dst.readAll(), std::string("payload"));
        REQUIRE(uds::Files::syncFile(dir + "/src.bin", &err));
        REQUIRE(!uds::Files::syncFile(dir + "/missing", &err));
        REQUIRE(!uds::Files::copyFileDurable(dir + "/missing", dir + "/x", &err));
    }

    void builtinRegistryCoversEveryDeclaredOp()
    {
        REQUIRE_MESSAGE(Interpreter::missingImplementations().empty(),
                        (::updraft::base::Text::join(Interpreter::missingImplementations(), ",")).c_str());
    }

    void registryIsCaseInsensitiveAndExtensible()
    {
        OpRegistry registry = OpRegistry::builtin();

        REQUIRE(registry.find("DetailPrint"));
        REQUIRE(!registry.find("RegWriteFoo"));

        const auto addOperation = [](OpRegistry& reg)
        {
            const auto cap = [](OpEnv&, const OpArgs&)
            {
                return OpOutcome{};
            };

            reg.add("RegWriteFoo", cap);
        };

        registry.addModule(addOperation);
        REQUIRE(registry.find("regwritefoo"));
        REQUIRE(!OpRegistry::shared().find("RegWriteFoo")); // extending a copy leaves the shared default untouched

        {
            const auto names = registry.names();

            REQUIRE(std::ranges::find(names, "detailprint") != names.end());
        }
    }

    void undoKindsCanBeRegistered()
    {
        UPDRAFT_COMPARE(Undo::apply(base::Json().set("k", "no_such_kind")),
                        std::string("unknown undo action 'no_such_kind'"));

        int called = 0;

        const auto handler = [&](const base::Json& a)
        {
            ++called;
            return a["fail"].asBool() ? std::string("boom") : std::string();
        };

        Undo::registerKind("test_kind", handler);
        UPDRAFT_COMPARE(Undo::apply(base::Json().set("k", "test_kind")), std::string());
        UPDRAFT_COMPARE(Undo::apply(base::Json().set("k", "test_kind").set("fail", true)), std::string("boom"));
        UPDRAFT_COMPARE(called, 2);
    }

    void envBackendsArePluggable()
    {
        REQUIRE(makeEnvBackend("linux"));
        REQUIRE(makeEnvBackend("macos"));
        REQUIRE(!makeEnvBackend("plan9"));

        struct Fake : EnvBackend
        {
            bool changePath(OpEnv&, const std::string&, const std::string&, const std::string&, std::string*) override
            {
                return true;
            }

            bool changeVar(OpEnv&, bool, const std::string&, const std::string&, const std::string&,
                           std::string*) override
            {
                return true;
            }
        };

        const auto factory = []
        {
            return std::make_unique<Fake>();
        };

        registerEnvBackend("plan9", factory);
        REQUIRE(makeEnvBackend("plan9"));
    }

    // Journals on people's disks hold these rows: an update has to undo what an earlier version did.
    void undoRowsKeepTheirForm()
    {
        const std::string odd = "/tmp/a \"q\" \\b\t\x01/\u00e9\u2028\U0001F600/</x>";
        const std::string text = base::Json(odd).dump();

        const Undo::List rows =
        {
            Undo::removeFile(odd),
            Undo::removeDir(odd),
            Undo::restoreFile(odd, "/b.bak", 0755),
            Undo::restoreMove(odd, "/x"),
            Undo::chmod(odd, 0),
            Undo::restoreSymlink(odd, "../t"),
            Undo::makeDir(odd, -1)
        };

        const std::string want =
            "[{\"k\":\"remove_file\",\"path\":" + text + "},{\"k\":\"remove_dir\",\"path\":" + text +
            "},{\"backup\":\"/b.bak\",\"k\":\"restore_file\",\"mode\":493,\"path\":" + text + "},{\"from\":" + text +
            ",\"k\":\"restore_move\",\"to\":\"/x\"},{\"k\":\"chmod\",\"mode\":0,\"path\":" + text +
            "},{\"k\":\"restore_symlink\",\"path\":" + text +
            ",\"target\":\"../t\"},{\"k\":\"make_dir\",\"mode\":-1,\"path\":" + text + "}]";

        UPDRAFT_COMPARE(base::Json(rows).dump(), want);
        UPDRAFT_COMPARE(text, std::string("\"/tmp/a \\\"q\\\" \\\\b\\t\\u0001/\u00e9\u2028\U0001F600/</x>\""));

        const auto back = base::Json::parse(want);

        REQUIRE(back);
        REQUIRE(back->array() == rows);
    }
};

UPDRAFT_CASE(TstUdsExtend, platformUndoKinds)
UPDRAFT_CASE(TstUdsExtend, durableCopyWritesTheBytesAndReportsMissingFiles)
UPDRAFT_CASE(TstUdsExtend, builtinRegistryCoversEveryDeclaredOp)
UPDRAFT_CASE(TstUdsExtend, registryIsCaseInsensitiveAndExtensible)
UPDRAFT_CASE(TstUdsExtend, undoKindsCanBeRegistered)
UPDRAFT_CASE(TstUdsExtend, envBackendsArePluggable)
UPDRAFT_CASE(TstUdsExtend, undoRowsKeepTheirForm)
