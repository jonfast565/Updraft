// +--------------------------------------------------------------------------------------------------+
// | File:        FuzzSupport.h                                                                       |
// | Description: Random mutations of an input, and the sample documents the fuzz tests of the        |
// |              parsers start from.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Random.h"
#include "support/RootText.h"
#include "support/TextOps.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <regex>
#include <string>

namespace
{

inline std::string mutate(::updraft::test::Random& rng, std::string in)
{
    const int rounds = 1 + int(rng.bounded(3u));
    for (int r = 0; r < rounds; ++r)
    {
        if (in.empty())
        {
            in += char(rng.bounded(256u));
            continue;
        }

        const int pos = int(rng.bounded(std::uint32_t(in.size())));
        switch (rng.bounded(7u))
        {
        case 0:
            in[pos] = char(in[pos] ^ (1 << rng.bounded(8u)));
            break; // bit flip
        case 1:
            in[pos] = char(rng.bounded(256u));
            break; // byte replace
        case 2:
            in.erase(pos, int(1 + rng.bounded(std::min<std::uint32_t>(16, std::uint32_t(std::ssize(in) - pos)))));
            break;
        case 3:
        {
            std::string junk;

            for (int i = 0, n = int(1 + rng.bounded(12u)); i < n; ++i)
            {
                junk += char(rng.bounded(256u));
            }

            in.insert(pos, junk);
            break;
        }
        case 4:
            in.resize(pos);
            break; // truncation
        case 5:
        {
            const int len = int(1 + rng.bounded(std::min<std::uint32_t>(32, std::uint32_t(std::ssize(in) - pos))));

            in.insert(pos, ::updraft::test::TextOps::mid(in, pos, len));
            break;
        } // duplicate a chunk
        default:
            in.insert(pos, rng.bounded(2u) ? "\"" : (rng.bounded(2u) ? "{" : "\\"));
            break; // structural characters
        }
    }

    return in;
}

constexpr int kTextIters = 3000;
constexpr int kBinaryIters = 400;

const std::string kManifest =
    R"({"product":"acme","version":"1.2.3","released":"2026-12-01T10:00:00Z","min_agent":"0.1.0",
 "upgrade_from":">=1.0.0 <2.0.0","downgrade_allowed":true,"notes_md":"hello",
 "artifacts":[{"platform":"linux-x64","asset":"a.upkg","size":10,"sha256":"0000000000000000000000000000000000000000000000000000000000000000"}]})";
const std::string kExternalManifest = R"({"product":"qt","version":"6.11.0","artifacts":[
 {"platform":"windows-x64","url":"https://download.qt.io/qt-online-installer.exe","size":4096,"sha256":"1111111111111111111111111111111111111111111111111111111111111111",
  "installer":{"type":"qtifw","args":["--accept-licenses","--root","{root}"],"success_codes":[0],"reboot_codes":[3010],"timeout_min":120,"root":"C:/Qt",
  "signer":{"subject":"The Qt Company Ltd."},"license":{"name":"LGPL","text_url":"https://qt.io/l","sha256":"2222222222222222222222222222222222222222222222222222222222222222"}}},
 {"platform":"macos-arm64","asset":"a.pkg","size":10,"sha256":"3333333333333333333333333333333333333333333333333333333333333333","installer":{"type":"pkg"}}]})";
const std::string kPolicy =
    R"({"serial":3,"format":2,"products":{"acme":{"channels":{"stable":{"version":"1.2.3","rollout_pct":50,"previous":"1.2.0",
 "install_at":"2026-12-20T02:00:00Z","predownload":true,"next":"1.3.0"}},
 "recalled":["1.1.0"],"pins":{"machine:m1":"1.0.0"},"platform_overrides":{"linux-x64":{"stable":"1.2.2"}},
 "schedules":{"host-group:lab":{"days":["sat"],"at":"03:00","duration_minutes":90}}}},
 "packages":{"vm-tools":{"channels":{"stable":"latest","lts":"2:12.5.0-1~deb13u1"},"pins":{"host-group:lab":"12.4.0-1"},
 "platform_overrides":{"linux-arm64":{"stable":"2:12.5.0-1"}}}}})";
const std::string kConfig =
    R"({"scope":"user","policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
    R"(","github_api":"https://api.github.com","products":[{"name":"p","repo":"o/r","health_check":["x"]},{"name":"vm","package":{"name":"open-vm-tools"}}],
 "os_packages":{"enabled":true,"remove":false,"timeout_minutes":20},"guest_tools":{"auto":true},"report":{"url":"https://fleet.example.com/v1/report","telemetry":true,"posture":true,"commands":true,"wake":{"network":"office-2"}},
 "maintenance_window":{"start":"01:00","end":"02:00","days":["mon"]},"install_schedule":{"days":["sun"],"at":"04:00"},"proxy":"http://p:1","max_bytes_per_sec":1000,
 "nearby":{"serve":{"enabled":true,"bind":"10.0.0.5","port":8071},"from":["http://10.0.0.6:8071"]},"wake":{"send":true},
 "netboot":{"enabled":true,"interface":"virbr1","address":"10.20.0.1","dhcp_range":["10.20.0.100","10.20.0.199"],"dns":["1.1.1.1"],
            "ipxe":{"bios":{"name":"undionly.kpxe","sha256":"0000000000000000000000000000000000000000000000000000000000000000"}}}})";

} // namespace
