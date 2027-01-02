// A copied VM becomes a machine of its own; everything else stays who it is.
#include "Fixture.h"
#include "MachineCopyMachine.h"
#include "support/Joined.h"
#include "TestEngine.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent_config/AgentConfig.h"

using updraft::base::Fs;
using updraft::base::Platform;
using updraft::base::Text;

namespace
{

const std::string kOne = MachineCopy::hashed("564d5b1a-0c3e-9b1f-1d2c-3a4b5c6d7e8f");
const std::string kTwo = MachineCopy::hashed("564D0000-1111-2222-3333-3A4B5C6D7E8F");

}

class TstMachineCopy
{
public:
    void aCopyIsANewMachine()
    {
        MachineCopyMachine machine;
        const std::string was = machine.start(kOne).machineId;

        UPDRAFT_COMPARE(was, Platform::machineId());
        REQUIRE(Fs::writeFileAtomic(machine.state + MachineIdentity::kFile, "{}"));
        REQUIRE(Fs::writeFileAtomic(machine.state + CentralSettings::kFile, "{}"));
        UPDRAFT_COMPARE(machine.start(kOne).machineId, was); // over a restart
        REQUIRE((machine.said.empty() || !Text::contains(machine.said.back(), "copy")));
        REQUIRE(Fs::existsAny(machine.state + MachineIdentity::kFile));

        const std::string looked = machine.start(kTwo, false).machineId; // only looking changes nothing

        REQUIRE(Fs::existsAny(machine.state + MachineIdentity::kFile));

        const std::string is = machine.start(kTwo).machineId;

        REQUIRE(is != was);
        UPDRAFT_COMPARE(looked, is);
        UPDRAFT_COMPARE(is.size(), std::size_t(32));
        REQUIRE(Text::contains(machine.said.back(), "is a copy of another"));
        REQUIRE((!Fs::existsAny(machine.state + MachineIdentity::kFile) &&
                 !Fs::existsAny(machine.state + CentralSettings::kFile)));
        REQUIRE((MachineCopy::isCopy(machine.state) && MachineCopy::hasOldWork(machine.state)));

        const auto said = machine.said.size();

        REQUIRE(Fs::writeFileAtomic(machine.state + MachineIdentity::kFile, "{}")); // it joined
        UPDRAFT_COMPARE(machine.start(kTwo).machineId, is);
        UPDRAFT_COMPARE(machine.start({}).machineId, is); // not known this time
        REQUIRE(Fs::existsAny(machine.state + MachineIdentity::kFile));
        UPDRAFT_COMPARE(machine.said.size(), said);
        MachineCopy::oldWorkGone(machine.state);
        REQUIRE((!MachineCopy::hasOldWork(machine.state) && MachineCopy::isCopy(machine.state)));
        REQUIRE(machine.start(MachineCopy::hashed("12345678123456781234567812345678")).machineId !=
                is); // a copy of the copy
    }

    // A token in the machine's own file is for its owner's eyes.
    void aTokenIsNotLeftReadable()
    {
#ifndef _WIN32
        namespace fs = std::filesystem;

        const auto open = [](MachineCopyMachine& m)
        {
            fs::permissions(Fs::path(m.file), fs::perms(0644));
        };

        const auto mode = [](const MachineCopyMachine& m)
        {
            return int(fs::status(Fs::path(m.file)).permissions());
        };

        MachineCopyMachine none;
        MachineCopyMachine some(R"(,"github_token":"made-up")");

        for (MachineCopyMachine* m : { &none, &some })
        {
            open(*m);
            m->start(kOne, false);
        }

        UPDRAFT_COMPARE(mode(some), 0644); // only looking changes nothing

        for (MachineCopyMachine* m : { &none, &some })
        {
            m->start(kOne);
        }

        UPDRAFT_COMPARE(mode(none), 0644);
        UPDRAFT_COMPARE(mode(some), 0600);

        const auto matches = [](const std::string& s)
        {
            return Text::contains(s, "github_token");
        };

        REQUIRE(std::ranges::any_of(some.said, matches));
#endif
    }

    // What the original was asked to do is not the copy's; what it has seen stays, so nothing is run a second time.
    void theOriginalsWorkIsDropped()
    {
        agenttest::Fixture fixture;

        REQUIRE(fixture.init());

        const AgentConfig cfg = fixture.config();
        std::string why;

        const auto life = [&](const std::function<void(AgentEngine&)>& then)
        {
            agenttest::TestEngine engine(cfg);

            REQUIRE_MESSAGE(engine.start(&why), why);
            then(engine);
        };

        const auto checkNothingCopied = [](AgentEngine& e)
        {
            REQUIRE(!e.status().contains("copiedVm"));

            for (const char* key : { "restart.plan", "scripts.tasks", "fetch.queue" })
            {
                REQUIRE(e.db().setSetting(key, "[]"));
            }

            REQUIRE(e.db().setSetting("updates.holds", "[]"));
            REQUIRE(e.db().queueReport("{}", 100));
        };

        life(checkNothingCopied);

        const std::string seen = [&]
        {
            std::string text;

            const auto keepAccepted = [&](AgentEngine& e)
            {
                text = e.db().setting("policy.accepted");
            };

            life(keepAccepted);
            return text;
        }();

        REQUIRE(
            Fs::writeFileAtomic(cfg.stateDir + MachineCopy::kFile,
                                R"({"format":1,"hardware":"a","machine":"b","from":"c","copy":true,"old_work":true})"));

        const auto checkNothingKept = [&](AgentEngine& e)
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
        };

        life(checkNothingKept);
    }

    void theUnknownChangesNothing()
    {
        MachineCopyMachine machine;
        const std::string was = machine.start({}).machineId; // physical, or it may not look

        REQUIRE(!Fs::existsAny(machine.state + MachineCopy::kFile));
        UPDRAFT_COMPARE(machine.start(kOne).machineId, was); // seen for the first time
        UPDRAFT_COMPARE(machine.start({}).machineId, was);
        REQUIRE(Fs::writeFileAtomic(machine.state + MachineCopy::kFile, "not json"));
        UPDRAFT_COMPARE(machine.start(kTwo).machineId, was);
        REQUIRE(machine.said.empty());
    }

    void anOwnersNameWins()
    {
        MachineCopyMachine machine(R"(,"machine_id":"front-desk")");

        UPDRAFT_COMPARE(machine.start(kOne).machineId, std::string("front-desk"));

        const std::string copy = machine.start(kTwo).machineId;

        REQUIRE(copy != "front-desk"); // the copied file names the original

        const std::string text = Fs::readFile(machine.file, 1 << 20).value();

        REQUIRE(Fs::writeFileAtomic(machine.file, Text::replaceAll(text, "front-desk", "back-desk")));
        UPDRAFT_COMPARE(machine.start(kTwo).machineId, std::string("back-desk"));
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

        const std::string vendor = "sys/class/dmi/id/sys_vendor";
        const std::string uuid = "sys/class/dmi/id/product_uuid";
        const std::string id = "564d5b1a-0c3e-9b1f-1d2c-3a4b5c6d7e8f\n";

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
        const std::string bios = std::string("\0\x05\0\0\x01", 5) + std::string("Maker\0\0", 7);
        const std::string id = "0123456789abcdef";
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
                seed = seed * 1103515245 + 12345;
                junk[seed / 65536 % junk.size()] = char(seed >> 24);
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
