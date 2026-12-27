// A copied VM becomes a machine of its own; everything else stays who it is.
#include "AgentFixture.h"
#include "Joined.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/certs/Certificate.h"

using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Platform;
using updraft::base::Text;

namespace
{

const std::string kOne = MachineCopy::hashed("564d5b1a-0c3e-9b1f-1d2c-3a4b5c6d7e8f"),
                  kTwo = MachineCopy::hashed("564D0000-1111-2222-3333-3A4B5C6D7E8F");

struct Machine
{
    test::TempDir dir;
    std::vector<std::string> said;
    std::string file = dir.path() + "/agent.json", state = dir.path() + "/state";

    explicit Machine(const std::string& more = {})
    {
        REQUIRE(Fs::makeDirs(state));
        const std::string root =
            Json(certs::Certificate::parse(agenttest::Fixture().config().rootCertificate, nullptr)->text()).dump();
        const std::string text = R"({"scope":"user","state_dir":")" + state +
                                 R"(","source":{"kind":"https","url":"https://u.example/"},"root_certificate":)" +
                                 root + R"(,"products":[])" + more + "}";
        REQUIRE(Fs::writeFileAtomic(file, text, Fs::Access::Private));
    }

    AgentConfig start(const std::string& hardware, bool starting = true)
    {
        std::string why;
        const auto c = CentralSettings::load(
            file, &why,
            [this](const std::string&, const std::string& m)
            {
                said.push_back(m);
            },
            starting, hardware);
        REQUIRE_MESSAGE(c, why);

        if (starting)
        {
            MachineCopy::remember(*c, hardware);
        }

        return *c;
    }
};

} // namespace

class TstMachineCopy
{
public:
    void aCopyIsANewMachine()
    {
        Machine m;
        const std::string was = m.start(kOne).machineId;
        UPDRAFT_COMPARE(was, Platform::machineId());
        REQUIRE(Fs::writeFileAtomic(m.state + MachineIdentity::kFile, "{}"));
        REQUIRE(Fs::writeFileAtomic(m.state + CentralSettings::kFile, "{}"));
        UPDRAFT_COMPARE(m.start(kOne).machineId, was); // over a restart
        REQUIRE((m.said.empty() || !Text::contains(m.said.back(), "copy")));
        REQUIRE(Fs::existsAny(m.state + MachineIdentity::kFile));

        const std::string looked = m.start(kTwo, false).machineId; // only looking changes nothing
        REQUIRE(Fs::existsAny(m.state + MachineIdentity::kFile));
        const std::string is = m.start(kTwo).machineId;
        REQUIRE(is != was);
        UPDRAFT_COMPARE(looked, is);
        UPDRAFT_COMPARE(is.size(), std::size_t(32));
        REQUIRE(Text::contains(m.said.back(), "is a copy of another"));
        REQUIRE((!Fs::existsAny(m.state + MachineIdentity::kFile) && !Fs::existsAny(m.state + CentralSettings::kFile)));
        REQUIRE((MachineCopy::isCopy(m.state) && MachineCopy::hasOldWork(m.state)));

        const auto said = m.said.size();
        REQUIRE(Fs::writeFileAtomic(m.state + MachineIdentity::kFile, "{}")); // it joined
        UPDRAFT_COMPARE(m.start(kTwo).machineId, is);
        UPDRAFT_COMPARE(m.start({}).machineId, is); // not known this time
        REQUIRE(Fs::existsAny(m.state + MachineIdentity::kFile));
        UPDRAFT_COMPARE(m.said.size(), said);
        MachineCopy::oldWorkGone(m.state);
        REQUIRE((!MachineCopy::hasOldWork(m.state) && MachineCopy::isCopy(m.state)));
        REQUIRE(m.start(MachineCopy::hashed("12345678123456781234567812345678")).machineId != is); // a copy of the copy
    }

    // A token in the machine's own file is for its owner's eyes.
    void aTokenIsNotLeftReadable()
    {
#ifndef _WIN32
        namespace fs = std::filesystem;
        const auto open = [](Machine& m)
        {
            fs::permissions(Fs::path(m.file), fs::perms(0644));
        };

        const auto mode = [](const Machine& m)
        {
            return int(fs::status(Fs::path(m.file)).permissions());
        };

        Machine none, some(R"(,"github_token":"made-up")");

        for (Machine* m : { &none, &some })
        {
            open(*m);
            m->start(kOne, false);
        }

        UPDRAFT_COMPARE(mode(some), 0644); // only looking changes nothing

        for (Machine* m : { &none, &some })
        {
            m->start(kOne);
        }

        UPDRAFT_COMPARE(mode(none), 0644);
        UPDRAFT_COMPARE(mode(some), 0600);
        REQUIRE(std::ranges::any_of(some.said,
                                    [](const std::string& s)
                                    {
                                        return Text::contains(s, "github_token");
                                    }));
#endif
    }

    // What the original was asked to do is not the copy's; what it has seen stays, so nothing is run a second time.
    void theOriginalsWorkIsDropped()
    {
        agenttest::Fixture f;
        REQUIRE(f.init());
        const AgentConfig cfg = f.config();
        std::string why;
        const auto life = [&](const std::function<void(AgentEngine&)>& then)
        {
            agenttest::TestEngine e(cfg);
            REQUIRE_MESSAGE(e.start(&why), why);
            then(e);
        };

        life(
            [](AgentEngine& e)
            {
                REQUIRE(!e.status().contains("copiedVm"));

                for (const char* key : { "restart.plan", "scripts.tasks", "fetch.queue" })
                {
                    REQUIRE(e.db().setSetting(key, "[]"));
                }

                REQUIRE(e.db().setSetting("updates.holds", "[]"));
                REQUIRE(e.db().queueReport("{}", 100));
            });
        const std::string seen = [&]
        {
            std::string v;
            life(
                [&](AgentEngine& e)
                {
                    v = e.db().setting("policy.accepted");
                });
            return v;
        }();
        REQUIRE(
            Fs::writeFileAtomic(cfg.stateDir + MachineCopy::kFile,
                                R"({"format":1,"hardware":"a","machine":"b","from":"c","copy":true,"old_work":true})"));
        life(
            [&](AgentEngine& e)
            {
                for (const char* key : { "restart.plan", "scripts.tasks", "fetch.queue" })
                {
                    UPDRAFT_COMPARE(e.db().setting(key), std::string());
                }

                UPDRAFT_COMPARE(e.db().setting("updates.holds"),
                                std::string("[]")); // what is held on this disk has to be let go here
                UPDRAFT_COMPARE(e.db().setting("policy.accepted"), seen);
                UPDRAFT_COMPARE(e.db().pendingReportCount(), 0);
                REQUIRE(e.status()["copiedVm"].asBool());
                REQUIRE(!MachineCopy::hasOldWork(cfg.stateDir));
                REQUIRE(Text::contains(e.history(20).dump(), "is a copy of another"));
            });
    }

    void theUnknownChangesNothing()
    {
        Machine m;
        const std::string was = m.start({}).machineId; // physical, or it may not look
        REQUIRE(!Fs::existsAny(m.state + MachineCopy::kFile));
        UPDRAFT_COMPARE(m.start(kOne).machineId, was); // seen for the first time
        UPDRAFT_COMPARE(m.start({}).machineId, was);
        REQUIRE(Fs::writeFileAtomic(m.state + MachineCopy::kFile, "not json"));
        UPDRAFT_COMPARE(m.start(kTwo).machineId, was);
        REQUIRE(m.said.empty());
    }

    void anOwnersNameWins()
    {
        Machine m(R"(,"machine_id":"front-desk")");
        UPDRAFT_COMPARE(m.start(kOne).machineId, std::string("front-desk"));
        const std::string copy = m.start(kTwo).machineId;
        REQUIRE(copy != "front-desk"); // the copied file names the original
        const std::string text = Fs::readFile(m.file, 1 << 20).value();
        REQUIRE(Fs::writeFileAtomic(m.file, Text::replaceAll(text, "front-desk", "back-desk")));
        UPDRAFT_COMPARE(m.start(kTwo).machineId, std::string("back-desk"));
    }

    void hardwareIsReadOnlyInVms()
    {
        const auto tree = [](const std::map<std::string, std::string>& files)
        {
            auto dir = std::make_unique<test::TempDir>();

            for (const auto& [path, text] : files)
            {
                Fs::makeDirs(dir->filePath(path.substr(0, path.find_last_of('/'))));
                Fs::writeFileAtomic(dir->filePath(path), text);
            }

            return dir;
        };

        const std::string vendor = "sys/class/dmi/id/sys_vendor", uuid = "sys/class/dmi/id/product_uuid",
                          id = "564d5b1a-0c3e-9b1f-1d2c-3a4b5c6d7e8f\n";
        UPDRAFT_COMPARE(MachineCopy::fromRoot(tree({ { vendor, "VMware, Inc.\n" }, { uuid, id } })->path()), kOne);
        UPDRAFT_COMPARE(
            MachineCopy::fromRoot(
                tree({ { vendor, "Dell Inc.\n" }, { uuid, id }, { "proc/cpuinfo", "processor : 0\nflags : fpu\n" } })
                    ->path()),
            std::string());
        UPDRAFT_COMPARE(MachineCopy::fromRoot(tree({ { vendor, "Dell Inc.\n" }, { uuid, id } })->path()),
                        std::string()); // no word on whether it is a VM
        UPDRAFT_COMPARE(MachineCopy::fromRoot(tree({ { vendor, "QEMU\n" } })->path()), std::string());
        UPDRAFT_COMPARE(
            MachineCopy::fromRoot(tree({ { vendor, "QEMU\n" }, { uuid, id }, { "run/.containerenv", "" } })->path()),
            std::string());

        for (const char* bad :
             {
                 "", "x", "00000000-0000-0000-0000-000000000000", "FFFFFFFF-FFFF-FFFF-FFFF-FFFFFFFFFFFF",
                 "03000200-0400-0500-0006-000700080009", "564d5b1a-0c3e-9b1f-1d2c-3a4b5c6d7e8"
             })
        {
            REQUIRE_MESSAGE(MachineCopy::hashed(bad).empty(), bad);
        }

        REQUIRE(!Text::contains(kOne, "564d5b1a"));
    }

    void smbiosTables()
    {
        const std::string bios = std::string("\0\x05\0\0\x01", 5) + std::string("Maker\0\0", 7),
                          id = "0123456789abcdef";
        const std::string system = std::string("\x01\x1b\x01\0\x01\x02\x03\x04", 8) + id + std::string("\x06\0\0", 3) +
                                   std::string("A\0\0", 3);
        UPDRAFT_COMPARE(MachineCopy::fromSmbios(bios + system), base::Crypto::toHex(id));

        for (std::size_t n = 0; n < bios.size() + 24; ++n)
        {
            REQUIRE(MachineCopy::fromSmbios((bios + system).substr(0, n)).empty());
        }

        REQUIRE(MachineCopy::fromSmbios(std::string("\x01\x08\0\0\0\0\0\0\0\0", 10)).empty()); // an old one without
        REQUIRE(MachineCopy::fromSmbios(std::string(64, '\0')).empty());

        std::uint32_t seed = 7;
        for (int i = 0; i < 20000; ++i)
        {
            std::string junk = bios + system;

            for (int k = 0; k < 3; ++k)
            {
                junk[(seed = seed * 1103515245 + 12345) / 65536 % junk.size()] = char(seed >> 24);
            }

            const std::string got = MachineCopy::fromSmbios(junk);
            REQUIRE((got.empty() || got.size() == 32));
        }
    }
};

UPDRAFT_CASE(TstMachineCopy, aCopyIsANewMachine)
UPDRAFT_CASE(TstMachineCopy, aTokenIsNotLeftReadable)
UPDRAFT_CASE(TstMachineCopy, theOriginalsWorkIsDropped)
UPDRAFT_CASE(TstMachineCopy, theUnknownChangesNothing)
UPDRAFT_CASE(TstMachineCopy, anOwnersNameWins)
UPDRAFT_CASE(TstMachineCopy, hardwareIsReadOnlyInVms)
UPDRAFT_CASE(TstMachineCopy, smbiosTables)
