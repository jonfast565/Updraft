// +--------------------------------------------------------------------------------------------------+
// | File:        QtFuzzSupport.h                                                                     |
// | Description: Random damage to a QByteArray: flipped, replaced and removed bytes, for comparison  |
// |              tests.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QByteArray>
#include <QRandomGenerator>

#include <algorithm>

namespace
{

QByteArray mutate(QRandomGenerator& rng, QByteArray in)
{
    const int rounds = 1 + int(rng.bounded(3u));
    for (int r = 0; r < rounds; ++r)
    {
        if (in.isEmpty())
        {
            in.append(char(rng.bounded(256u)));
            continue;
        }

        const int pos = int(rng.bounded(quint32(in.size())));
        switch (rng.bounded(7u))
        {
        case 0:
            in[pos] = char(in[pos] ^ (1 << rng.bounded(8u)));
            break; // bit flip
        case 1:
            in[pos] = char(rng.bounded(256u));
            break; // byte replace
        case 2:
            in.remove(pos, int(1 + rng.bounded(std::min<quint32>(16, quint32(in.size() - pos)))));
            break;
        case 3:
        {
            QByteArray junk;

            for (int i = 0, n = int(1 + rng.bounded(12u)); i < n; ++i)
            {
                junk.append(char(rng.bounded(256u)));
            }

            in.insert(pos, junk);
            break;
        }
        case 4:
            in.truncate(pos);
            break; // truncation
        case 5:
        {
            const int len = int(1 + rng.bounded(std::min<quint32>(32, quint32(in.size() - pos))));

            in.insert(pos, in.mid(pos, len));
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

const QByteArray kManifest =
    R"({"product":"acme","version":"1.2.3","released":"2026-12-01T10:00:00Z","min_agent":"0.1.0",
 "upgrade_from":">=1.0.0 <2.0.0","downgrade_allowed":true,"notes_md":"hello",
 "artifacts":[{"platform":"linux-x64","asset":"a.upkg","size":10,"sha256":"0000000000000000000000000000000000000000000000000000000000000000"}]})";
const QByteArray kExternalManifest = R"({"product":"qt","version":"6.11.0","artifacts":[
 {"platform":"windows-x64","url":"https://download.qt.io/qt-online-installer.exe","size":4096,"sha256":"1111111111111111111111111111111111111111111111111111111111111111",
  "installer":{"type":"qtifw","args":["--accept-licenses","--root","{root}"],"success_codes":[0],"reboot_codes":[3010],"timeout_min":120,"root":"C:/Qt",
  "signer":{"subject":"The Qt Company Ltd."},"license":{"name":"LGPL","text_url":"https://qt.io/l","sha256":"2222222222222222222222222222222222222222222222222222222222222222"}}},
 {"platform":"macos-arm64","asset":"a.pkg","size":10,"sha256":"3333333333333333333333333333333333333333333333333333333333333333","installer":{"type":"pkg"}}]})";
const QByteArray kPolicy =
    R"({"serial":3,"format":2,"products":{"acme":{"channels":{"stable":{"version":"1.2.3","rollout_pct":50,"previous":"1.2.0",
 "install_at":"2026-12-20T02:00:00Z","predownload":true,"next":"1.3.0"}},
 "recalled":["1.1.0"],"pins":{"machine:m1":"1.0.0"},"platform_overrides":{"linux-x64":{"stable":"1.2.2"}},
 "schedules":{"host-group:lab":{"days":["sat"],"at":"03:00","duration_minutes":90}}}}})";
const QByteArray kConfig =
    R"({"scope":"user","policy_repo":"a/b","root_certificate":"AAAA","github_api":"https://api.github.com","products":[{"name":"p","repo":"o/r","health_check":["x"]}],
 "maintenance_window":{"start":"01:00","end":"02:00","days":["mon"]},"install_schedule":{"days":["sun"],"at":"04:00"},"proxy":"http://p:1","max_bytes_per_sec":1000})";

} // namespace
