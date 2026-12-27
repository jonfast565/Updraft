// Mutation fuzzing of what root reads for a boot server: a Mac program's header before it is copied, the network's
// settings, and what an agent asks of the boot helper. Fixed seeds;
// nothing may crash, hang or half-accept.
#include "FuzzSupport.h"
#include "support/Random.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Json.h"
#include "updraft/base/NetNames.h"
#include "updraft/boot_net/BootHost.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/boot_net/HelperWire.h"
#include "updraft/boot_net/MachO.h"
#if __has_include("updraft/boot_helper/HelperConfig.h")
#include "updraft/boot_helper/HelperConfig.h"
#endif

#if __has_include("updraft/boot_helper/HelperConfig.h")
#define HAVE_HELPER 1
#endif
#ifndef _WIN32
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::boot_net;

class TstFuzzBootNet
{
public:
    void programsAreReadWholeOrNot()
    {
        test::Random rng(0xB007);
        std::string seed("\xcf\xfa\xed\xfe\x0c\0\0\x01\0\0\0\0\x02\0\0\0\x01\0\0\0\x30\0\0\0\0\0\0\0\0\0\0\0", 32);
        seed += std::string("\x0c\0\0\0\x30\0\0\0\x18\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 24) + "/usr/lib/libS.dylib" +
                std::string(5, '\0');
        REQUIRE(MachO::foreign(seed).empty());
        std::string fat("\xca\xfe\xba\xbe\0\0\0\x01\x01\0\0\x0c\0\0\0\0\0\0\0\x1c\0\0\0\x50\0\0\0\0", 28);
        fat += seed;
        REQUIRE(MachO::foreign(fat).empty());

        for (const std::string& s : { seed, fat })
        {
            for (int i = 0; i < kTextIters; ++i)
            {
                const std::string changed = mutate(rng, s);
                const auto libraries = MachO::libraries(changed);

                if (!libraries)
                {
                    REQUIRE(!MachO::foreign(changed).empty());
                    continue;
                }

                for (const std::string& l : *libraries)
                {
                    REQUIRE((!l.empty() && l.size() < changed.size()));
                }
            }
        }
    }

    void networksAreReadWholeOrNot()
    {
        test::Random rng(0xB008);
        const std::string seed =
            R"({"dhcp":"dnsmasq","interface":"en0","address":"10.0.0.20","dhcp_range":["10.0.0.100","10.0.0.150"],"router":"10.0.0.1","dns":["1.1.1.1"],"ipxe":{"efi":{"name":"ipxe.efi","sha256":")" +
            std::string(64, 'a') + R"("}}})";
        BootNetwork n;
        std::string why;
        REQUIRE_MESSAGE(BootNetwork::read(*base::Json::parse(seed), "", &n, &why), why);

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto o = base::Json::parse(mutate(rng, seed));
            why.clear();

            if (!o)
            {
                continue;
            }

            if (!BootNetwork::read(*o, "", &n, &why))
            {
                REQUIRE(!why.empty());
                continue;
            }

            BootNetwork again;
            REQUIRE_MESSAGE(BootNetwork::read(n.toJson(), "", &again, &why), why);
            REQUIRE(n == again);

            for (const std::string& text : { n.interfaceName, n.address, n.rangeFirst, n.router })
            {
                REQUIRE(text.find('\n') == std::string::npos); // one line of dnsmasq's config each
            }
        }
    }

    void requestsAreReadWholeOrNot()
    {
        test::Random rng(0xB009);
        const std::string seed =
            R"({"hosts":[{"mac":"52:54:00:aa:bb:cc","hostname":"web01"},{"mac":"52:54:00:aa:bb:cd","hostname":"web02"}]})";
        std::vector<BootHost> hosts;
        std::string why;
        REQUIRE_MESSAGE(HelperWire::readHosts(*base::Json::parse(seed), &hosts, &why), why);

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto o = base::Json::parse(mutate(rng, seed));

            if (!o)
            {
                continue;
            }

            hosts.clear();

            if (!HelperWire::readHosts(*o, &hosts, &why))
            {
                REQUIRE(hosts.empty());
                continue;
            }

            for (const BootHost& h : hosts)
            {
                REQUIRE((base::NetNames::mac(h.mac) && base::NetNames::host(h.hostname)));
            }
        }
    }

    void theHelpersConfigIsReadWholeOrNot()
    {
#ifdef HAVE_HELPER
        test::Random rng(0xB00A);
        const std::string seed =
            R"({"uid":501,"user":"jon","network":{"dhcp":"proxy","interface":"en0","address":"10.0.0.20","ipxe":{"efi":{"name":"ipxe.efi","sha256":")" +
            std::string(64, 'a') + R"("}}}})";
        boot_helper::HelperConfig c;
        std::string why;
        REQUIRE_MESSAGE(boot_helper::HelperConfig::read(*base::Json::parse(seed), &c, &why), why);

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto o = base::Json::parse(mutate(rng, seed));
            why.clear();

            if (!o)
            {
                continue;
            }

            if (!boot_helper::HelperConfig::read(*o, &c, &why))
            {
                REQUIRE(!why.empty());
                continue;
            }

            REQUIRE((c.uid > 0 && c.network.dhcp != BootNetwork::Dhcp::None));
        }
#endif
    }
};

UPDRAFT_CASE(TstFuzzBootNet, requestsAreReadWholeOrNot)
UPDRAFT_CASE(TstFuzzBootNet, theHelpersConfigIsReadWholeOrNot)
UPDRAFT_CASE(TstFuzzBootNet, programsAreReadWholeOrNot)
UPDRAFT_CASE(TstFuzzBootNet, networksAreReadWholeOrNot)
